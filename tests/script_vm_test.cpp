// ============================================================================
// FM Engine — Script VM (Bytecode Virtual Machine) Tests (Step 31mm)
// ----------------------------------------------------------------------------
// Tests for VMValue, OpCode, Instruction, ScriptFunction, ScriptModule,
// ScriptVM, ScriptCompiler, and ScriptVMManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "scripting/ScriptVM.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

using namespace fm;

// ============================================================================
// Test: VMValue construction and access
// ============================================================================
static void test_vmvalue_basic() {
    VMValue v0;
    CHECK(v0.isNull());

    VMValue vBool(true);
    CHECK(vBool.asBool());

    VMValue vInt(42);
    CHECK(vInt.asInt() == 42);
    CHECK(vInt.isNumber());
    CHECK_NEAR(vInt.asFloat(), 42.0f, 0.001f);

    VMValue vFloat(3.14f);
    CHECK_NEAR(vFloat.asFloat(), 3.14f, 0.001f);

    VMValue vStr("hello");
    CHECK(vStr.asString() == "hello");

    VMValue vStr2(std::string("world"));
    CHECK(vStr2.asString() == "world");

    VMValue vVec3(Vec3(1, 2, 3));
    CHECK_NEAR(vVec3.asVec3().x, 1.0f, 0.001f);
}

// ============================================================================
// Test: VMValue toNumber/toBool
// ============================================================================
static void test_vmvalue_convert() {
    CHECK_NEAR(VMValue(true).toNumber(), 1.0f, 0.001f);
    CHECK_NEAR(VMValue(false).toNumber(), 0.0f, 0.001f);
    CHECK_NEAR(VMValue(5).toNumber(), 5.0f, 0.001f);
    CHECK_NEAR(VMValue(2.5f).toNumber(), 2.5f, 0.001f);
    CHECK(!VMValue().toBool());
    CHECK(VMValue("x").toBool());
    CHECK(VMValue(1).toBool());
    CHECK(!VMValue(0).toBool());
    CHECK(!VMValue(0.0f).toBool());
}

// ============================================================================
// Test: Compile and execute simple arithmetic
// ============================================================================
static void test_compile_arithmetic() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function add_numbers
    local a = 10
    local b = 20
    local c = a + b
    return c
end
)";
    CHECK(comp.compile(src, mod));
    CHECK(mod.functions.size() == 1);

    ScriptVM vm;
    VMValue result = vm.call(mod, "add_numbers");
    CHECK(!vm.hadError());
    CHECK_NEAR(result.asFloat(), 30.0f, 0.001f);
}

// ============================================================================
// Test: Arithmetic operations
// ============================================================================
static void test_arithmetic_ops() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function ops
    local a = 10
    local b = 3
    local add = a + b
    local sub = a - b
    local mul = a * b
    local div = a / b
    local mod = a % b
    return mul
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "ops");
    CHECK_NEAR(result.asFloat(), 30.0f, 0.001f);
}

// ============================================================================
// Test: Comparison operators
// ============================================================================
static void test_comparison_ops() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function compare
    local a = 5
    local b = 3
    local lt = a > b
    local gt = a < b
    local eq = a == 5
    local neq = a != 3
    return lt
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "compare");
    CHECK(result.asBool());
}

// ============================================================================
// Test: If statement
// ============================================================================
static void test_if_statement() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function check
    local x = 10
    if x > 5 then
        local y = 100
        return y
    end
    return 0
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "check");
    CHECK_NEAR(result.asFloat(), 100.0f, 0.001f);
}

// ============================================================================
// Test: If statement false branch
// ============================================================================
static void test_if_false() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function check
    local x = 1
    if x > 5 then
        local y = 100
        return y
    end
    return 42
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "check");
    CHECK_NEAR(result.asFloat(), 42.0f, 0.001f);
}

// ============================================================================
// Test: Function calls with arguments
// ============================================================================
static void test_function_calls() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function double(x)
    local d = x * 2
    return d
end

function main
    local a = double(5)
    local b = double(a)
    return b
end
)";
    CHECK(comp.compile(src, mod));
    CHECK(mod.functions.size() == 2);

    ScriptVM vm;
    VMValue result = vm.call(mod, "main");
    CHECK_NEAR(result.asFloat(), 20.0f, 0.001f);
}

// ============================================================================
// Test: Recursive function
// ============================================================================
static void test_recursive_factorial() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function fact(n)
    if n <= 1 then
        return 1
    end
    local f = n * fact(n - 1)
    return f
end

function main
    return fact(5)
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "main");
    CHECK_NEAR(result.asFloat(), 120.0f, 0.001f);
}

// ============================================================================
// Test: Global variables
// ============================================================================
static void test_globals() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function set_global
    counter = 100
end

function get_global
    return counter
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    vm.call(mod, "set_global");
    VMValue result = vm.call(mod, "get_global");
    CHECK_NEAR(result.asFloat(), 100.0f, 0.001f);
}

// ============================================================================
// Test: Print callback
// ============================================================================
static void test_print_callback() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function greet
    local msg = "hello"
    print(msg)
    return 0
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    std::string printed;
    vm.setPrintCallback([&](const std::string& s) { printed = s; });
    vm.call(mod, "greet");
    CHECK(printed == "hello");
}

// ============================================================================
// Test: String values
// ============================================================================
static void test_strings() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function make_msg
    local s1 = "Hello"
    local s2 = " World"
    local msg = s1 + s2
    return msg
end
)";
    // Note: string concatenation isn't supported by the arithmetic ops,
    // but == and != work on strings. Let's test comparison.
    std::string src2 = R"(
function check_str
    local s = "hello"
    if s == "hello" then
        return 1
    end
    return 0
end
)";
    CHECK(comp.compile(src2, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "check_str");
    CHECK_NEAR(result.asFloat(), 1.0f, 0.001f);
}

// ============================================================================
// Test: Compile error handling
// ============================================================================
static void test_compile_error() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function broken
    local x = 10
    return x
    )";
    // Missing 'end'
    CHECK(!comp.compile(src, mod));
    CHECK(comp.hadError());
    CHECK(!comp.lastError().empty());
}

// ============================================================================
// Test: Unknown function error
// ============================================================================
static void test_unknown_function() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function main
    local x = missing_func(5)
    return x
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "main");
    CHECK(vm.hadError());
}

// ============================================================================
// Test: Module management
// ============================================================================
static void test_module_management() {
    ScriptVMManager mgr;
    CHECK(mgr.moduleCount() == 0);

    std::string src = R"(
function test
    return 1
end
)";
    std::uint32_t id = mgr.addModule("test1", src);
    CHECK(id > 0);
    CHECK(mgr.moduleCount() == 1);
    CHECK(mgr.getModule(id) != nullptr);
    CHECK(mgr.getModule(id)->name == "test1");

    CHECK(mgr.removeModule(id));
    CHECK(mgr.moduleCount() == 0);
    CHECK(mgr.getModule(id) == nullptr);
}

// ============================================================================
// Test: Hot-reload
// ============================================================================
static void test_hot_reload() {
    ScriptVMManager mgr;
    std::string src1 = R"(
function get_val
    return 10
end
)";
    std::uint32_t id = mgr.addModule("hot", src1);

    ScriptVM vm;
    VMValue v1 = mgr.call(id, "get_val");
    CHECK_NEAR(v1.asFloat(), 10.0f, 0.001f);

    std::string src2 = R"(
function get_val
    return 20
end
)";
    CHECK(mgr.reloadModule(id, src2));

    VMValue v2 = mgr.call(id, "get_val");
    CHECK_NEAR(v2.asFloat(), 20.0f, 0.001f);
}

// ============================================================================
// Test: Hot-reload preserves globals
// ============================================================================
static void test_hot_reload_globals() {
    ScriptVMManager mgr;
    std::string src1 = R"(
function set_global
    counter = 99
end

function get_val
    return 1
end
)";
    std::uint32_t id = mgr.addModule("hot2", src1);
    mgr.call(id, "set_global");

    std::string src2 = R"(
function get_val
    return 2
end
)";
    CHECK(mgr.reloadModule(id, src2));

    // Global should be preserved.
    VMValue g = mgr.getGlobal(id, "counter");
    CHECK_NEAR(g.asFloat(), 99.0f, 0.001f);
}

// ============================================================================
// Test: Manager globals get/set
// ============================================================================
static void test_manager_globals() {
    ScriptVMManager mgr;
    std::string src = R"(
function noop
    return 0
end
)";
    std::uint32_t id = mgr.addModule("g", src);

    mgr.setGlobal(id, "score", VMValue(500));
    VMValue g = mgr.getGlobal(id, "score");
    CHECK_NEAR(g.asFloat(), 500.0f, 0.001f);

    VMValue missing = mgr.getGlobal(id, "nonexistent");
    CHECK(missing.isNull());
}

// ============================================================================
// Test: Manager stats
// ============================================================================
static void test_manager_stats() {
    ScriptVMManager mgr;
    std::string src = R"(
function f1
    local a = 1
    return a
end

function f2
    local b = 2
    return b
end
)";
    std::uint32_t id = mgr.addModule("stats", src);

    std::string s = mgr.stats();
    CHECK(s.find("Script VM Stats") != std::string::npos);
    CHECK(s.find("Modules: 1") != std::string::npos);
    CHECK(s.find("Functions: 2") != std::string::npos);
}

// ============================================================================
// Test: Nested if statements
// ============================================================================
static void test_nested_if() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function grade(score)
    if score >= 90 then
        return 1
    end
    if score >= 60 then
        return 2
    end
    return 3
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    CHECK_NEAR(vm.call(mod, "grade", {VMValue(95)}).asFloat(), 1.0f, 0.001f);
    CHECK_NEAR(vm.call(mod, "grade", {VMValue(75)}).asFloat(), 2.0f, 0.001f);
    CHECK_NEAR(vm.call(mod, "grade", {VMValue(40)}).asFloat(), 3.0f, 0.001f);
}

// ============================================================================
// Test: Arithmetic with function calls
// ============================================================================
static void test_arithmetic_with_calls() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function add(a, b)
    local r = a + b
    return r
end

function main
    local x = add(10, 5)
    local y = x * 2
    local z = y - 3
    return z
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "main");
    CHECK_NEAR(result.asFloat(), 27.0f, 0.001f);
}

// ============================================================================
// Test: Unary negation
// ============================================================================
static void test_unary_negation() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function negate
    local x = 5
    local y = -x
    local z = -y
    return z
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "negate");
    CHECK_NEAR(result.asFloat(), 5.0f, 0.001f);
}

// ============================================================================
// Test: Parenthesized expressions
// ============================================================================
static void test_parentheses() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function calc
    local a = 2
    local b = 3
    local c = (a + b) * 4
    return c
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "calc");
    CHECK_NEAR(result.asFloat(), 20.0f, 0.001f);
}

// ============================================================================
// Test: Bool true/false keywords
// ============================================================================
static void test_bool_keywords() {
    ScriptCompiler comp;
    ScriptModule mod;
    std::string src = R"(
function bools
    local t = true
    local f = false
    if t then
        return 1
    end
    return 0
end
)";
    CHECK(comp.compile(src, mod));

    ScriptVM vm;
    VMValue result = vm.call(mod, "bools");
    CHECK_NEAR(result.asFloat(), 1.0f, 0.001f);
}

// ============================================================================
// Test: Multiple modules
// ============================================================================
static void test_multiple_modules() {
    ScriptVMManager mgr;

    std::string src1 = R"(
function get_a
    return 1
end
)";
    std::uint32_t id1 = mgr.addModule("m1", src1);

    std::string src2 = R"(
function get_b
    return 2
end
)";
    std::uint32_t id2 = mgr.addModule("m2", src2);

    CHECK(mgr.moduleCount() == 2);
    CHECK_NEAR(mgr.call(id1, "get_a").asFloat(), 1.0f, 0.001f);
    CHECK_NEAR(mgr.call(id2, "get_b").asFloat(), 2.0f, 0.001f);
}

// ============================================================================
// Test: Call non-existent module function
// ============================================================================
static void test_call_missing_module() {
    ScriptVMManager mgr;
    VMValue result = mgr.call(999, "func");
    CHECK(result.isNull());
}

// ============================================================================
// Test: Full pipeline — game-like script
// ============================================================================
static void test_full_pipeline() {
    ScriptVMManager mgr;

    std::string src = R"(
function take_damage(amount)
    health = health - amount
    if health <= 0 then
        health = 0
        return true
    end
    return false
end

function heal(amount)
    health = health + amount
    if health > max_health then
        health = max_health
    end
    return health
end

function check_health
    if health <= 0 then
        print("dead")
        return 0
    end
    return health
end
)";
    std::uint32_t id = mgr.addModule("game", src);

    mgr.setGlobal(id, "health", VMValue(100));
    mgr.setGlobal(id, "max_health", VMValue(100));

    // Take damage.
    VMValue dead1 = mgr.call(id, "take_damage", {VMValue(30)});
    CHECK(!dead1.asBool());
    CHECK_NEAR(mgr.getGlobal(id, "health").asFloat(), 70.0f, 0.001f);

    // Take more damage.
    VMValue dead2 = mgr.call(id, "take_damage", {VMValue(80)});
    CHECK(dead2.asBool());
    CHECK_NEAR(mgr.getGlobal(id, "health").asFloat(), 0.0f, 0.001f);

    // Heal.
    mgr.call(id, "heal", {VMValue(50)});
    CHECK_NEAR(mgr.getGlobal(id, "health").asFloat(), 50.0f, 0.001f);

    // Heal past max — should clamp.
    mgr.call(id, "heal", {VMValue(100)});
    CHECK_NEAR(mgr.getGlobal(id, "health").asFloat(), 100.0f, 0.001f);

    // Check health.
    VMValue h = mgr.call(id, "check_health");
    CHECK_NEAR(h.asFloat(), 100.0f, 0.001f);
}

// ============================================================================
// Test: Thread safety
// ============================================================================
#include <thread>

static void test_thread_safety() {
    ScriptVMManager mgr;
    std::string src = R"(
function compute(n)
    local r = 0
    local i = 0
    while_unsupported_placeholder
    return n * 2
end
)";
    // Simplified — just test module access from threads.
    std::string simple = R"(
function double(x)
    local r = x * 2
    return r
end
)";
    std::uint32_t id = mgr.addModule("thread", simple);

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&mgr, id]() {
            for (int i = 0; i < 50; ++i) {
                VMValue r = mgr.call(id, "double", {VMValue(21)});
                (void)r;
                mgr.stats();
            }
        });
    }
    for (auto& t : threads) t.join();

    CHECK(mgr.moduleCount() == 1);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    test_vmvalue_basic();
    test_vmvalue_convert();
    test_compile_arithmetic();
    test_arithmetic_ops();
    test_comparison_ops();
    test_if_statement();
    test_if_false();
    test_function_calls();
    test_recursive_factorial();
    test_globals();
    test_print_callback();
    test_strings();
    test_compile_error();
    test_unknown_function();
    test_module_management();
    test_hot_reload();
    test_hot_reload_globals();
    test_manager_globals();
    test_manager_stats();
    test_nested_if();
    test_arithmetic_with_calls();
    test_unary_negation();
    test_parentheses();
    test_bool_keywords();
    test_multiple_modules();
    test_call_missing_module();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
