// ============================================================================
// FM Engine — Networking RPC & State Sync Test (Step 28f)
// ============================================================================

#include "core/NetworkingRPC.h"

#include <iostream>
#include <string>
#include <vector>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (cond) { ++g_pass; }                                         \
        else { ++g_fail; std::cerr << "  FAIL: " << #cond               \
                                   << " (line " << __LINE__ << ")\n"; } \
    } while (0)

// ============================================================================
// RPCRegistry tests
// ============================================================================

static void testRPCRegistry() {
    std::cout << "\n-- RPCRegistry --\n";
    fm::RPCRegistry registry;

    CHECK(registry.methodCount() == 0);

    // Register methods
    std::uint32_t id1 = registry.registerMethod("add",
        [](std::vector<std::any> args) -> std::any {
            int a = std::any_cast<int>(args[0]);
            int b = std::any_cast<int>(args[1]);
            return std::any(a + b);
        });

    std::uint32_t id2 = registry.registerMethod("greet",
        [](std::vector<std::any> args) -> std::any {
            std::string name = std::any_cast<std::string>(args[0]);
            return std::any(std::string("Hello, " + name + "!"));
        });

    CHECK(id1 != 0);
    CHECK(id2 != 0);
    CHECK(id1 != id2);
    CHECK(registry.methodCount() == 2);

    // Check hasMethod
    CHECK(registry.hasMethod("add"));
    CHECK(registry.hasMethod("greet"));
    CHECK(!registry.hasMethod("missing"));
    CHECK(registry.hasMethod(id1));
    CHECK(registry.hasMethod(id2));
    CHECK(!registry.hasMethod(999));

    // Get method ID by name
    CHECK(registry.getMethodId("add") == id1);
    CHECK(registry.getMethodId("greet") == id2);
    CHECK(registry.getMethodId("missing") == 0);

    // Get method name by ID
    CHECK(registry.getMethodName(id1) == "add");
    CHECK(registry.getMethodName(id2) == "greet");
    CHECK(registry.getMethodName(999) == "");

    // Invoke
    auto result1 = registry.invoke(id1, {5, 3});
    CHECK(result1.type() == typeid(int));
    CHECK(std::any_cast<int>(result1) == 8);

    auto result2 = registry.invoke(id2, {std::string("World")});
    CHECK(result2.type() == typeid(std::string));
    CHECK(std::any_cast<std::string>(result2) == "Hello, World!");

    // Invoke non-existent
    auto result3 = registry.invoke(999, {});
    CHECK(!result3.has_value());

    // Get method names
    auto names = registry.getMethodNames();
    CHECK(names.size() == 2);
    bool hasAdd = false, hasGreet = false;
    for (const auto& n : names) {
        if (n == "add") hasAdd = true;
        if (n == "greet") hasGreet = true;
    }
    CHECK(hasAdd);
    CHECK(hasGreet);

    std::cout << "  ok: RPCRegistry\n";
}

// ============================================================================
// StateSync tests
// ============================================================================

static void testStateSync() {
    std::cout << "\n-- StateSync --\n";
    fm::StateSync sync;

    CHECK(sync.valueCount() == 0);
    CHECK(!sync.hasState("health"));

    // Set state
    sync.setState("health", {0x01, 0x02, 0x03, 0x04});
    sync.setState("score", {0xAA, 0xBB});

    CHECK(sync.valueCount() == 2);
    CHECK(sync.hasState("health"));
    CHECK(sync.hasState("score"));
    CHECK(!sync.hasState("missing"));

    // Get state
    auto health = sync.getState("health");
    CHECK(health == std::vector<std::uint8_t>({0x01, 0x02, 0x03, 0x04}));

    auto score = sync.getState("score");
    CHECK(score == std::vector<std::uint8_t>({0xAA, 0xBB}));

    // Get missing state (returns empty)
    auto missing = sync.getState("missing");
    CHECK(missing.empty());

    // Get version
    CHECK(sync.getVersion() == 2);

    // Get keys
    auto keys = sync.getKeys();
    CHECK(keys.size() == 2);
    bool hasHealth = false, hasScore = false;
    for (const auto& k : keys) {
        if (k == "health") hasHealth = true;
        if (k == "score") hasScore = true;
    }
    CHECK(hasHealth);
    CHECK(hasScore);

    // Snapshot
    auto snap = sync.snapshot();
    CHECK(snap.size() == 2);

    // Changed since
    auto changed = sync.changedSince(0);
    CHECK(changed.size() == 2);  // both changed since version 0

    auto changed2 = sync.changedSince(2);
    CHECK(changed2.size() == 0);  // nothing changed since version 2

    // Update callback
    bool callbackCalled = false;
    std::string callbackKey;
    sync.setUpdateCallback([&](const std::string& key, const std::vector<std::uint8_t>&, std::uint64_t) {
        callbackCalled = true;
        callbackKey = key;
    });

    // Apply snapshot
    fm::StateSync::StateEntry entry;
    entry.key = "mango";
    entry.data = {0xFF};
    entry.version = 10;
    sync.applySnapshot({entry});

    CHECK(callbackCalled);
    CHECK(callbackKey == "mango");
    CHECK(sync.hasState("mango"));

    // Clear
    sync.clear();
    CHECK(sync.valueCount() == 0);

    std::cout << "  ok: StateSync\n";
}

// ============================================================================
// RPCMessage serialization
// ============================================================================

static void testRPCMessageSerialization() {
    std::cout << "\n-- RPCMessage Serialization --\n";

    fm::RPCMessage rpc;
    rpc.type = fm::RPCType::Call;
    rpc.methodId = 42;
    rpc.callId = 100;
    rpc.methodName = "testMethod";
    rpc.args = {0x01, 0x02, 0x03};
    rpc.success = true;
    rpc.result = {0xAA, 0xBB};

    auto msg = rpc.toNetworkMessage(fm::NetworkMessage::ChannelRPC);
    CHECK(msg.channel == fm::NetworkMessage::ChannelRPC);
    CHECK(!msg.payload.empty());

    // Round-trip
    auto parsed = fm::RPCMessage::fromNetworkMessage(msg);
    CHECK(parsed.type == fm::RPCType::Call);
    CHECK(parsed.methodId == 42);
    CHECK(parsed.callId == 100);
    CHECK(parsed.methodName == "testMethod");
    CHECK(parsed.args == rpc.args);
    CHECK(parsed.success);
    CHECK(parsed.result == rpc.result);

    // Test with error
    fm::RPCMessage errorRpc;
    errorRpc.type = fm::RPCType::Response;
    errorRpc.methodId = 42;
    errorRpc.callId = 100;
    errorRpc.methodName = "testMethod";
    errorRpc.success = false;
    errorRpc.error = "Something went wrong";

    auto errorMsg = errorRpc.toNetworkMessage(fm::NetworkMessage::ChannelRPC);
    auto parsedError = fm::RPCMessage::fromNetworkMessage(errorMsg);
    CHECK(!parsedError.success);
    CHECK(parsedError.error == "Something went wrong");

    std::cout << "  ok: RPCMessage serialization\n";
}

// ============================================================================
// NetworkManager — RPC between two peers
// ============================================================================

static void testNetworkManagerRPC() {
    std::cout << "\n-- NetworkManager RPC --\n";

    fm::NetworkManager server;
    fm::NetworkManager client;

    // Register methods on server
    server.rpc().registerMethod("add",
        [](std::vector<std::any> args) -> std::any {
            int a = std::any_cast<int>(args[0]);
            int b = std::any_cast<int>(args[1]);
            return std::any(a + b);
        });

    server.rpc().registerMethod("getHealth",
        [](std::vector<std::any>) -> std::any {
            return std::any(100);
        });

    // Register methods on client
    client.rpc().registerMethod("setHealth",
        [](std::vector<std::any> args) -> std::any {
            int h = std::any_cast<int>(args[0]);
            return std::any(h);
        });

    // Connect
    CHECK(server.connectTo(client.transport()));
    CHECK(server.isConnected());
    CHECK(client.isConnected());
    CHECK(server.peerCount() == 1);

    // Client calls server's add method
    std::any result = std::any();
    bool success = false;
    std::string error;

    auto callId = client.callRPC("add", {10, 20},
        [&](std::any res, bool ok, const std::string& err) {
            result = res;
            success = ok;
            error = err;
        });

    CHECK(callId != 0);

    // Poll both sides
    client.poll();
    server.poll();  // server receives call
    server.poll();  // server sends response
    client.poll();  // client receives response

    CHECK(success);
    CHECK(result.type() == typeid(int));
    CHECK(std::any_cast<int>(result) == 30);

    // Test getHealth
    result = std::any();
    success = false;
    client.callRPC("getHealth", {},
        [&](std::any res, bool ok, const std::string&) {
            result = res;
            success = ok;
        });

    client.poll();
    server.poll();
    server.poll();
    client.poll();

    CHECK(success);
    CHECK(std::any_cast<int>(result) == 100);

    // Test notify (one-way)
    int notifyCount = 0;
    server.rpc().registerMethod("onNotify",
        [&](std::vector<std::any>) -> std::any {
            notifyCount++;
            return std::any();
        });

    client.notifyRPC("onNotify", {});

    client.poll();
    server.poll();
    server.poll();
    CHECK(notifyCount == 1);

    // Test cancel
    auto cancelId = client.callRPC("add", {1, 2}, [](std::any, bool, const std::string&) {});
    client.cancelRPC(cancelId);
    CHECK(true);  // just verifying cancel doesn't crash

    // Test calling unregistered method - call succeeds (returns callId)
    // but the response will indicate failure
    auto badCall = client.callRPC("missing", {}, [](std::any, bool, const std::string&) {});
    CHECK(badCall != 0);

    server.disconnectAll();
    client.disconnectAll();
    CHECK(!server.isConnected());

    std::cout << "  ok: NetworkManager RPC\n";
}

// ============================================================================
// NetworkManager — State sync
// ============================================================================

static void testNetworkManagerStateSync() {
    std::cout << "\n-- NetworkManager State Sync --\n";

    fm::NetworkManager server;
    fm::NetworkManager client;

    CHECK(server.connectTo(client.transport()));

    // Set state on server
    server.stateSync().setState("playerPos", {0x01, 0x02, 0x03});
    server.stateSync().setState("playerHealth", {0x64, 0x00});

    // Server sends snapshot
    server.sendStateSnapshot();
    client.poll();
    server.poll();

    // Client should have received the state
    CHECK(client.stateSync().hasState("playerPos"));
    CHECK(client.stateSync().hasState("playerHealth"));

    auto pos = client.stateSync().getState("playerPos");
    CHECK(pos == std::vector<std::uint8_t>({0x01, 0x02, 0x03}));

    auto health = client.stateSync().getState("playerHealth");
    CHECK(health == std::vector<std::uint8_t>({0x64, 0x00}));

    // Client sends state back
    client.stateSync().setState("clientScore", {0xFF, 0xEE});
    client.sendStateSnapshot();
    client.poll();
    server.poll();

    CHECK(server.stateSync().hasState("clientScore"));
    auto score = server.stateSync().getState("clientScore");
    CHECK(score == std::vector<std::uint8_t>({0xFF, 0xEE}));

    // Update callback
    bool callbackCalled = false;
    client.stateSync().setUpdateCallback([&](const std::string& key, const std::vector<std::uint8_t>&, std::uint64_t) {
        if (key == "playerPos") callbackCalled = true;
    });

    server.stateSync().setState("playerPos", {0x10, 0x20, 0x30});
    server.sendStateSnapshot();
    client.poll();
    server.poll();

    CHECK(callbackCalled);

    server.disconnectAll();
    client.disconnectAll();

    std::cout << "  ok: NetworkManager State Sync\n";
}

// ============================================================================
// Serialization round-trip
// ============================================================================

static void testSerializationRoundTrip() {
    std::cout << "\n-- Serialization Round-Trip --\n";

    // Test int
    std::vector<std::any> intArgs = {42, -5, 0};
    auto serialized = fm::rpc_serialization::serializeArgs(intArgs);
    auto deserialized = fm::rpc_serialization::deserializeArgs(serialized);
    CHECK(deserialized.size() == 3);
    CHECK(std::any_cast<int>(deserialized[0]) == 42);
    CHECK(std::any_cast<int>(deserialized[1]) == -5);
    CHECK(std::any_cast<int>(deserialized[2]) == 0);

    // Test float
    std::vector<std::any> floatArgs = {3.14f, -0.5f, 100.0f};
    serialized = fm::rpc_serialization::serializeArgs(floatArgs);
    deserialized = fm::rpc_serialization::deserializeArgs(serialized);
    CHECK(deserialized.size() == 3);
    CHECK(std::any_cast<float>(deserialized[0]) == 3.14f);
    CHECK(std::any_cast<float>(deserialized[1]) == -0.5f);
    CHECK(std::any_cast<float>(deserialized[2]) == 100.0f);

    // Test string
    std::vector<std::any> strArgs = {std::string("hello"), std::string("world")};
    serialized = fm::rpc_serialization::serializeArgs(strArgs);
    deserialized = fm::rpc_serialization::deserializeArgs(serialized);
    CHECK(deserialized.size() == 2);
    CHECK(std::any_cast<std::string>(deserialized[0]) == "hello");
    CHECK(std::any_cast<std::string>(deserialized[1]) == "world");

    // Test bool
    std::vector<std::any> boolArgs = {true, false, true};
    serialized = fm::rpc_serialization::serializeArgs(boolArgs);
    deserialized = fm::rpc_serialization::deserializeArgs(serialized);
    CHECK(deserialized.size() == 3);
    CHECK(std::any_cast<bool>(deserialized[0]));
    CHECK(!std::any_cast<bool>(deserialized[1]));
    CHECK(std::any_cast<bool>(deserialized[2]));

    // Test mixed
    std::vector<std::any> mixedArgs = {42, 3.14f, std::string("mixed"), true};
    serialized = fm::rpc_serialization::serializeArgs(mixedArgs);
    deserialized = fm::rpc_serialization::deserializeArgs(serialized);
    CHECK(deserialized.size() == 4);
    CHECK(std::any_cast<int>(deserialized[0]) == 42);
    CHECK(std::any_cast<float>(deserialized[1]) == 3.14f);
    CHECK(std::any_cast<std::string>(deserialized[2]) == "mixed");
    CHECK(std::any_cast<bool>(deserialized[3]));

    // Test empty
    serialized = fm::rpc_serialization::serializeArgs({});
    deserialized = fm::rpc_serialization::deserializeArgs(serialized);
    CHECK(deserialized.empty());

    std::cout << "  ok: Serialization round-trip\n";
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "=== FM Engine Networking RPC & State Sync Tests ===\n";

    testRPCRegistry();
    testStateSync();
    testRPCMessageSerialization();
    testNetworkManagerRPC();
    testNetworkManagerStateSync();
    testSerializationRoundTrip();

    std::cout << "\n=== Results: " << g_pass << " passed, " << g_fail << " failed ===\n";
    return g_fail > 0 ? 1 : 0;
}
