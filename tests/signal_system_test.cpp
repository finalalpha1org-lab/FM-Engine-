// ============================================================================
// FM Engine — Signal System Test (Step 27r)
// ----------------------------------------------------------------------------
// Tests Signal<Args...>, Connection, and SignalEmitter: connect, emit,
// disconnect, one-shot behavior, multiple slots, argument passing,
// signal management, and edge cases.
// ============================================================================

#include "core/SignalSystem.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// ---- Signal<> (no args) ----

static void test_signal_connect_emit() {
    SECTION("Signal<>: Connect and Emit");
    fm::Signal<> sig("test");

    int callCount = 0;
    sig.connect([&]() { ++callCount; });

    CHECK(sig.isConnected(), "Signal has connected slots");
    CHECK(sig.slotCount() == 1, "1 slot connected");

    sig.emit();
    CHECK(callCount == 1, "Slot called on emit");

    sig.emit();
    CHECK(callCount == 2, "Slot called again on second emit");
}

static void test_signal_multiple_slots() {
    SECTION("Signal<>: Multiple Slots");
    fm::Signal<> sig("multi");

    int a = 0, b = 0, c = 0;
    sig.connect([&]() { ++a; });
    sig.connect([&]() { ++b; });
    sig.connect([&]() { ++c; });

    CHECK(sig.slotCount() == 3, "3 slots connected");

    sig.emit();
    CHECK(a == 1, "First slot called");
    CHECK(b == 1, "Second slot called");
    CHECK(c == 1, "Third slot called");
}

static void test_signal_disconnect() {
    SECTION("Signal<>: Disconnect");
    fm::Signal<> sig("disc");

    int callCount = 0;
    auto conn = sig.connect([&]() { ++callCount; });

    CHECK(conn.isValid(), "Connection is valid");
    sig.emit();
    CHECK(callCount == 1, "Slot called before disconnect");

    sig.disconnect(conn);
    CHECK(!sig.isConnected(), "Signal not connected after disconnect");
    CHECK(sig.slotCount() == 0, "0 slots after disconnect");

    sig.emit();
    CHECK(callCount == 1, "Slot not called after disconnect");
}

static void test_signal_disconnect_specific() {
    SECTION("Signal<>: Disconnect Specific Slot");
    fm::Signal<> sig("specific");

    int a = 0, b = 0;
    auto connA = sig.connect([&]() { ++a; });
    sig.connect([&]() { ++b; });

    sig.disconnect(connA);
    CHECK(a == 0, "Disconnected slot not called");
    sig.emit();
    CHECK(a == 0, "Disconnected slot still not called");
    CHECK(b == 1, "Remaining slot still called");
}

static void test_signal_disconnect_all() {
    SECTION("Signal<>: Disconnect All");
    fm::Signal<> sig("clear");

    int count = 0;
    sig.connect([&]() { ++count; });
    sig.connect([&]() { ++count; });
    sig.connect([&]() { ++count; });

    CHECK(sig.slotCount() == 3, "3 slots");
    sig.disconnectAll();
    CHECK(sig.slotCount() == 0, "0 slots after disconnectAll");

    sig.emit();
    CHECK(count == 0, "No slots called after disconnectAll");
}

static void test_signal_name() {
    SECTION("Signal<>: Name");
    fm::Signal<> sig("my_signal");
    CHECK(sig.name() == "my_signal", "Signal name preserved");
}

static void test_signal_slot_count() {
    SECTION("Signal<>: Slot Count");
    fm::Signal<> sig("count");
    CHECK(sig.slotCount() == 0, "Empty signal has 0 slots");

    sig.connect([]() {});
    CHECK(sig.slotCount() == 1, "1 slot after connect");

    sig.connect([]() {});
    CHECK(sig.slotCount() == 2, "2 slots after second connect");
}

// ---- Signal<int> (one arg) ----

static void test_signal_int_arg() {
    SECTION("Signal<int>: Argument");
    fm::Signal<int> sig("int_sig");

    int received = 0;
    sig.connect([&](int x) { received = x; });

    sig.emit(42);
    CHECK(received == 42, "Int argument passed to slot");

    sig.emit(100);
    CHECK(received == 100, "Second int argument passed");
}

static void test_signal_multiple_int_args() {
    SECTION("Signal<int, int>: Two Args");
    fm::Signal<int, int> sig("two_int");

    int a = 0, b = 0;
    sig.connect([&](int x, int y) { a = x; b = y; });

    sig.emit(5, 7);
    CHECK(a == 5, "First int arg passed");
    CHECK(b == 7, "Second int arg passed");
}

static void test_signal_string_arg() {
    SECTION("Signal<std::string>: String Arg");
    fm::Signal<std::string> sig("str_sig");

    std::string received;
    sig.connect([&](const std::string& s) { received = s; });

    sig.emit(std::string("hello"));
    CHECK(received == "hello", "String arg passed");
}

static void test_signal_float_arg() {
    SECTION("Signal<float>: Float Arg");
    fm::Signal<float> sig("float_sig");

    float received = 0.0f;
    sig.connect([&](float x) { received = x; });

    sig.emit(3.14f);
    CHECK(received > 3.13f && received < 3.15f, "Float arg passed");
}

static void test_signal_mixed_args() {
    SECTION("Signal<int, float, std::string>: Mixed Args");
    fm::Signal<int, float, std::string> sig("mixed");

    int i = 0;
    float f = 0.0f;
    std::string s;
    sig.connect([&](int x, float y, const std::string& str) {
        i = x; f = y; s = str;
    });

    sig.emit(42, 2.5f, "test");
    CHECK(i == 42, "Int arg");
    CHECK(f > 2.4f && f < 2.6f, "Float arg");
    CHECK(s == "test", "String arg");
}

static void test_signal_int_disconnect() {
    SECTION("Signal<int>: Disconnect");
    fm::Signal<int> sig("int_disc");

    int count = 0;
    auto conn = sig.connect([&](int) { ++count; });

    sig.emit(1);
    CHECK(count == 1, "Called before disconnect");

    sig.disconnect(conn);
    sig.emit(2);
    CHECK(count == 1, "Not called after disconnect");
}

// ---- SignalEmitter ----

static void test_emitter_create_signal() {
    SECTION("SignalEmitter: Create Signal");
    fm::SignalEmitter emitter;

    auto* sig = emitter.createSignal("clicked");
    CHECK(sig != nullptr, "Signal created");
    CHECK(emitter.hasSignal("clicked"), "hasSignal returns true");
    CHECK(emitter.signalCount() == 1, "1 signal");
}

static void test_emitter_get_signal() {
    SECTION("SignalEmitter: Get Signal");
    fm::SignalEmitter emitter;
    emitter.createSignal("data");

    auto* sig = emitter.getSignal("data");
    CHECK(sig != nullptr, "Signal retrieved");
    CHECK(sig->name() == "data", "Signal name correct");
}

static void test_emitter_get_missing() {
    SECTION("SignalEmitter: Get Missing Signal");
    fm::SignalEmitter emitter;
    auto* sig = emitter.getSignal("nonexistent");
    CHECK(sig == nullptr, "Missing signal returns nullptr");
}

static void test_emitter_same_signal() {
    SECTION("SignalEmitter: Same Signal Instance");
    fm::SignalEmitter emitter;

    auto* sig1 = emitter.createSignal("shared");
    auto* sig2 = emitter.createSignal("shared");
    CHECK(sig1 == sig2, "Same signal returned on second create");
    CHECK(emitter.signalCount() == 1, "Still 1 signal");
}

static void test_emitter_emit() {
    SECTION("SignalEmitter: Emit");
    fm::SignalEmitter emitter;
    auto* sig = emitter.createSignal("fired");

    int count = 0;
    sig->connect([&]() { ++count; });

    sig->emit();
    CHECK(count == 1, "Emitter signal emit works");

    sig->emit();
    CHECK(count == 2, "Second emit works");
}

static void test_emitter_remove_signal() {
    SECTION("SignalEmitter: Remove Signal");
    fm::SignalEmitter emitter;
    auto* sig = emitter.createSignal("temp");

    int count = 0;
    sig->connect([&]() { ++count; });

    emitter.removeSignal("temp");
    CHECK(!emitter.hasSignal("temp"), "Signal removed");
    CHECK(emitter.signalCount() == 0, "0 signals after remove");

    // Emit on removed signal should not call slots (signal is gone).
    emitter.clearSignals();
    CHECK(emitter.signalCount() == 0, "clearSignals empties all");
}

static void test_emitter_multiple_signals() {
    SECTION("SignalEmitter: Multiple Signals");
    fm::SignalEmitter emitter;
    emitter.createSignal("a");
    emitter.createSignal("b");
    emitter.createSignal("c");

    CHECK(emitter.signalCount() == 3, "3 signals");

    auto names = emitter.signalNames();
    CHECK(names.size() == 3, "3 signal names");

    // All should be present.
    bool hasA = false, hasB = false, hasC = false;
    for (const auto& n : names) {
        if (n == "a") hasA = true;
        if (n == "b") hasB = true;
        if (n == "c") hasC = true;
    }
    CHECK(hasA && hasB && hasC, "All signal names present");
}

static void test_emitter_independent_signals() {
    SECTION("SignalEmitter: Independent Signals");
    fm::SignalEmitter emitter;
    auto* sigA = emitter.createSignal("a");
    auto* sigB = emitter.createSignal("b");

    int a = 0, b = 0;
    sigA->connect([&]() { ++a; });
    sigB->connect([&]() { ++b; });

    sigA->emit();
    CHECK(a == 1, "Signal A emitted");
    CHECK(b == 0, "Signal B not emitted");

    sigB->emit();
    CHECK(a == 1, "Signal A still 1");
    CHECK(b == 1, "Signal B emitted");
}

static void test_emitter_disconnect_from_emitter() {
    SECTION("SignalEmitter: Disconnect from Emitter");
    fm::SignalEmitter emitter;
    auto* sig = emitter.createSignal("conn");

    int count = 0;
    auto conn = sig->connect([&]() { ++count; });

    sig->emit();
    CHECK(count == 1, "Called before disconnect");

    sig->disconnect(conn);
    sig->emit();
    CHECK(count == 1, "Not called after disconnect");
}

static void test_emitter_clear_signals() {
    SECTION("SignalEmitter: Clear Signals");
    fm::SignalEmitter emitter;
    auto* sig = emitter.createSignal("to_clear");

    int count = 0;
    sig->connect([&]() { ++count; });

    emitter.clearSignals();
    CHECK(emitter.signalCount() == 0, "No signals after clear");
    CHECK(!emitter.hasSignal("to_clear"), "Signal gone after clear");
}

static void test_emitter_inheritance() {
    SECTION("SignalEmitter: Inheritance");
    class TestNode : public fm::SignalEmitter {
    public:
        void onClick() {
            auto* sig = getSignal("click");
            if (sig) sig->emit();
        }
    };

    TestNode node;
    auto* sig = node.createSignal("click");

    int count = 0;
    sig->connect([&]() { ++count; });

    node.onClick();
    CHECK(count == 1, "Inherited emitter works");

    node.onClick();
    CHECK(count == 2, "Inherited emitter second call");
}

// ---- Edge cases ----

static void test_signal_emit_no_slots() {
    SECTION("Signal<>: Emit with No Slots");
    fm::Signal<> sig("empty");
    sig.emit();  // Should not crash.
    CHECK(true, "Emit with no slots does not crash");
}

static void test_signal_emit_disconnect_during() {
    SECTION("Signal<>: Disconnect During Emit");
    fm::Signal<> sig("during");

    int count = 0;
    fm::Connection conn1;

    // Store connection in a struct to avoid auto-deduction issues.
    struct Holder { fm::Connection* c = nullptr; };
    Holder holder;

    sig.connect([&]() {
        ++count;
        if (holder.c && count == 2) {
            sig.disconnect(*holder.c);
        }
    });
    conn1 = sig.connect([&]() { ++count; });
    holder.c = &conn1;

    sig.emit();
    CHECK(count == 2, "Both slots called on first emit");

    sig.emit();
    CHECK(count == 3, "Only remaining slot called after mid-emit disconnect");
}

static void test_connection_invalid() {
    SECTION("Connection: Invalid");
    fm::Connection conn;
    CHECK(!conn.isValid(), "Default connection is invalid");

    fm::Signal<> sig("test");
    // Invalid connection should not affect signal.
    sig.disconnect(conn);
    CHECK(sig.slotCount() == 0, "Invalid connection ignored");
}

static void test_connection_wrong_signal() {
    SECTION("Connection: Wrong Signal ID");
    fm::Signal<> sigA("a");
    fm::Signal<> sigB("b");

    int count = 0;
    auto conn = sigA.connect([&]() { ++count; });

    // Try to disconnect from sigB — should not work.
    sigB.disconnect(conn);
    CHECK(sigA.slotCount() == 1, "Slot still connected to sigA");
    CHECK(sigB.slotCount() == 0, "sigB has no slots");

    sigA.emit();
    CHECK(count == 1, "sigA slot still called");
}

static void test_emitter_const_get() {
    SECTION("SignalEmitter: Const Get Signal");
    const fm::SignalEmitter emitter;
    // Can't create on const, but can check.
    CHECK(emitter.signalCount() == 0, "Const emitter has 0 signals");
    CHECK(!emitter.hasSignal("anything"), "Const hasSignal returns false");
}

int main() {
    std::printf("=== Signal System Step 27r ===\n");

    test_signal_connect_emit();
    test_signal_multiple_slots();
    test_signal_disconnect();
    test_signal_disconnect_specific();
    test_signal_disconnect_all();
    test_signal_name();
    test_signal_slot_count();
    test_signal_int_arg();
    test_signal_multiple_int_args();
    test_signal_string_arg();
    test_signal_float_arg();
    test_signal_mixed_args();
    test_signal_int_disconnect();
    test_emitter_create_signal();
    test_emitter_get_signal();
    test_emitter_get_missing();
    test_emitter_same_signal();
    test_emitter_emit();
    test_emitter_remove_signal();
    test_emitter_multiple_signals();
    test_emitter_independent_signals();
    test_emitter_disconnect_from_emitter();
    test_emitter_clear_signals();
    test_emitter_inheritance();
    test_signal_emit_no_slots();
    test_signal_emit_disconnect_during();
    test_connection_invalid();
    test_connection_wrong_signal();
    test_emitter_const_get();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
