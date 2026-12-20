// ============================================================================
// FM Engine — Networking Test (Step 27f)
// ----------------------------------------------------------------------------
// Tests the NetworkMessage serialization, LoopbackTransport, and
// NetworkTransport: connect, send, receive, channel routing, and
// handler management.
// ============================================================================

#include "core/Networking.h"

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

// ---- NetworkMessage serialization ----

static void test_message_defaults() {
    SECTION("NetworkMessage: Defaults");
    fm::NetworkMessage msg;
    CHECK(msg.channel == 0, "Default channel is 0");
    CHECK(msg.isEmpty(), "Default payload is empty");
    CHECK(msg.isValid(), "Default message is valid");
}

static void test_message_serialize_roundtrip() {
    SECTION("NetworkMessage: Serialize Roundtrip");
    std::vector<std::uint8_t> payload = {1, 2, 3, 4, 5};
    fm::NetworkMessage msg(fm::NetworkMessage::ChannelChat, payload);

    auto bytes = msg.serialize();
    CHECK(bytes.size() == 4 + payload.size(), "Serialized size = header + payload");
    CHECK(bytes[0] == 1 && bytes[1] == 0, "Channel bytes (channel 1)");

    fm::NetworkMessage decoded = fm::NetworkMessage::deserialize(bytes);
    CHECK(decoded.channel == 1, "Deserialized channel matches");
    CHECK(decoded.payload.size() == payload.size(), "Deserialized payload size");
    CHECK(decoded.payload == payload, "Deserialized payload matches");
}

static void test_message_serialize_channel_high() {
    SECTION("NetworkMessage: High Channel");
    fm::NetworkMessage msg;
    msg.channel = 0x01020304;
    msg.payload = {0xAA};

    auto bytes = msg.serialize();
    fm::NetworkMessage decoded = fm::NetworkMessage::deserialize(bytes);
    CHECK(decoded.channel == 0x01020304, "High channel roundtrips");
    CHECK(decoded.payload.size() == 1, "Payload preserved");
}

static void test_message_deserialize_empty() {
    SECTION("NetworkMessage: Deserialize Empty");
    fm::NetworkMessage msg = fm::NetworkMessage::deserialize({});
    CHECK(msg.isEmpty(), "Empty data produces empty message");
    CHECK(msg.channel == 0, "Empty data produces channel 0");
}

static void test_message_deserialize_short() {
    SECTION("NetworkMessage: Deserialize Short (< 4 bytes)");
    std::vector<std::uint8_t> shortData = {0x01, 0x02};
    fm::NetworkMessage msg = fm::NetworkMessage::deserialize(shortData);
    CHECK(msg.isEmpty(), "Short data produces empty payload");
}

static void test_message_from_string() {
    SECTION("NetworkMessage: FromString");
    auto msg = fm::NetworkMessage::fromString(fm::NetworkMessage::ChannelChat, "Hello");
    CHECK(msg.channel == fm::NetworkMessage::ChannelChat, "Channel set from string");
    CHECK(msg.toString() == "Hello", "String payload roundtrips");
}

static void test_message_invalid_channel() {
    SECTION("NetworkMessage: Invalid Channel");
    fm::NetworkMessage msg;
    msg.channel = fm::NetworkMessage::MaxChannels;
    CHECK(!msg.isValid(), "Channel == MaxChannels is invalid");

    msg.channel = fm::NetworkMessage::MaxChannels + 1;
    CHECK(!msg.isValid(), "Channel > MaxChannels is invalid");

    msg.channel = fm::NetworkMessage::ChannelPlayerInput;
    CHECK(msg.isValid(), "ChannelPlayerInput is valid");
}

// ---- LoopbackTransport ----

static void test_loopback_connect() {
    SECTION("LoopbackTransport: Connect");
    fm::LoopbackTransport t(1);
    CHECK(t.status() == fm::TransportStatus::Disconnected, "Initially disconnected");
    CHECK(!t.isConnected(), "Initially not connected");

    bool ok = t.connect("localhost", 8080);
    CHECK(ok, "Connect succeeds");
    CHECK(t.status() == fm::TransportStatus::Connected, "Status is connected");
    CHECK(t.isConnected(), "isConnected returns true");
}

static void test_loopback_send_receive() {
    SECTION("LoopbackTransport: Send/Receive");
    fm::LoopbackTransport a(1);
    fm::LoopbackTransport b(2);
    a.connect("localhost", 8080);
    b.connect("localhost", 8081);
    a.setPeer(&b);
    b.setPeer(&a);

    std::vector<std::uint8_t> data = {10, 20, 30};
    bool sent = a.send(data);
    CHECK(sent, "Send succeeds");
    CHECK(b.queuedMessageCount() == 1, "1 message queued on peer");

    auto received = b.receive();
    CHECK(received.size() == 1, "1 message received");
    CHECK(received[0] == data, "Received data matches");
    CHECK(b.queuedMessageCount() == 0, "Receive queue drained");
}

static void test_loopback_disconnect() {
    SECTION("LoopbackTransport: Disconnect");
    fm::LoopbackTransport a(1);
    fm::LoopbackTransport b(2);
    a.connect("localhost", 8080);
    b.connect("localhost", 8081);
    a.setPeer(&b);
    b.setPeer(&a);

    CHECK(a.isConnected(), "Connected before disconnect");
    a.disconnect();
    CHECK(a.status() == fm::TransportStatus::Disconnected, "A disconnected");
    CHECK(!a.isConnected(), "A isConnected false");
    CHECK(!b.isConnected(), "B also disconnected (peer cleanup)");

    // Send should fail after disconnect.
    std::vector<std::uint8_t> data = {1};
    CHECK(!a.send(data), "Send fails after disconnect");
}

static void test_loopback_send_no_peer() {
    SECTION("LoopbackTransport: Send Without Peer");
    fm::LoopbackTransport t(1);
    t.connect("localhost", 8080);
    // No peer set.
    std::vector<std::uint8_t> data = {1};
    CHECK(!t.send(data), "Send fails without peer");
}

// ---- NetworkTransport ----

static void test_transport_connect() {
    SECTION("NetworkTransport: Connect");
    fm::NetworkTransport t;
    CHECK(!t.isConnected(), "Initially disconnected");

    bool ok = t.connect("localhost", 8080);
    CHECK(ok, "Connect succeeds");
    CHECK(t.isConnected(), "Is connected after connect");
}

static void test_transport_send_receive() {
    SECTION("NetworkTransport: Send/Receive");
    fm::NetworkTransport a;
    fm::NetworkTransport b;
    a.connect("localhost", 8080);
    b.connect("localhost", 8081);

    // Get the raw transports and pair them.
    auto* ta = static_cast<fm::LoopbackTransport*>(a.transport());
    auto* tb = static_cast<fm::LoopbackTransport*>(b.transport());
    ta->setPeer(tb);
    tb->setPeer(ta);

    // Send a string message from A to B.
    auto sent = a.sendString(fm::NetworkMessage::ChannelChat, "Hello");
    CHECK(sent, "Send string succeeds");

    // Receive on B.
    int receivedValue = 0;
    b.addHandler(fm::NetworkMessage::ChannelChat,
        [&](const fm::NetworkMessage& msg) {
            if (msg.toString() == "Hello") ++receivedValue;
        });

    std::size_t count = b.receive();
    CHECK(count == 1, "1 message received");
    CHECK(receivedValue == 1, "Handler called with correct message");
}

static void test_transport_channel_routing() {
    SECTION("NetworkTransport: Channel Routing");
    fm::NetworkTransport a;
    fm::NetworkTransport b;
    a.connect("localhost", 8080);
    b.connect("localhost", 8081);

    auto* ta = static_cast<fm::LoopbackTransport*>(a.transport());
    auto* tb = static_cast<fm::LoopbackTransport*>(b.transport());
    ta->setPeer(tb);
    tb->setPeer(ta);

    // Handlers on different channels.
    int chatCount = 0, rpcCount = 0;
    b.addHandler(fm::NetworkMessage::ChannelChat,
        [&](const fm::NetworkMessage&) { ++chatCount; });
    b.addHandler(fm::NetworkMessage::ChannelRPC,
        [&](const fm::NetworkMessage&) { ++rpcCount; });

    a.sendString(fm::NetworkMessage::ChannelChat, "Hi");
    a.sendString(fm::NetworkMessage::ChannelRPC, "Call");
    a.sendString(fm::NetworkMessage::ChannelChat, "Hey");

    std::size_t count = b.receive();
    CHECK(count == 3, "3 messages received");
    CHECK(chatCount == 2, "Chat handler called twice");
    CHECK(rpcCount == 1, "RPC handler called once");
}

static void test_transport_multiple_handlers_channel() {
    SECTION("NetworkTransport: Multiple Handlers on Channel");
    fm::NetworkTransport a;
    fm::NetworkTransport b;
    a.connect("localhost", 8080);
    b.connect("localhost", 8081);

    auto* ta = static_cast<fm::LoopbackTransport*>(a.transport());
    auto* tb = static_cast<fm::LoopbackTransport*>(b.transport());
    ta->setPeer(tb);
    tb->setPeer(ta);

    int count1 = 0, count2 = 0;
    b.addHandler(fm::NetworkMessage::ChannelChat,
        [&](const fm::NetworkMessage&) { ++count1; });
    b.addHandler(fm::NetworkMessage::ChannelChat,
        [&](const fm::NetworkMessage&) { ++count2; });

    a.sendString(fm::NetworkMessage::ChannelChat, "X");
    b.receive();

    CHECK(count1 == 1, "First handler called");
    CHECK(count2 == 1, "Second handler called");
    CHECK(b.handlerCount(fm::NetworkMessage::ChannelChat) == 2, "2 handlers on channel");
}

static void test_transport_remove_handler() {
    SECTION("NetworkTransport: Remove Handler");
    fm::NetworkTransport a;
    fm::NetworkTransport b;
    a.connect("localhost", 8080);
    b.connect("localhost", 8081);

    auto* ta = static_cast<fm::LoopbackTransport*>(a.transport());
    auto* tb = static_cast<fm::LoopbackTransport*>(b.transport());
    ta->setPeer(tb);
    tb->setPeer(ta);

    int count = 0;
    std::size_t handlerId = b.addHandler(fm::NetworkMessage::ChannelChat,
        [&](const fm::NetworkMessage&) { ++count; });

    a.sendString(fm::NetworkMessage::ChannelChat, "One");
    b.receive();
    CHECK(count == 1, "Handler called before removal");

    bool removed = b.removeHandler(handlerId);
    CHECK(removed, "Handler removed");
    CHECK(b.handlerCount(fm::NetworkMessage::ChannelChat) == 0, "0 handlers after removal");

    a.sendString(fm::NetworkMessage::ChannelChat, "Two");
    b.receive();
    CHECK(count == 1, "Handler not called after removal");
}

static void test_transport_send_disconnected() {
    SECTION("NetworkTransport: Send When Disconnected");
    fm::NetworkTransport t;
    CHECK(!t.isConnected(), "Not connected");

    fm::NetworkMessage msg;
    CHECK(!t.send(msg), "Send fails when disconnected");

    t.connect("localhost", 8080);
    // Send needs a peer to route to.
    fm::LoopbackTransport peer(2);
    peer.connect("localhost", 8081);
    auto* tp = static_cast<fm::LoopbackTransport*>(t.transport());
    tp->setPeer(&peer);
    CHECK(t.send(msg), "Send succeeds when connected");
}

static void test_transport_clear_handlers() {
    SECTION("NetworkTransport: Clear Handlers");
    fm::NetworkTransport t;
    t.addHandler(fm::NetworkMessage::ChannelChat,
        [](const fm::NetworkMessage&) {});
    t.addHandler(fm::NetworkMessage::ChannelRPC,
        [](const fm::NetworkMessage&) {});

    CHECK(t.handlerCount(fm::NetworkMessage::ChannelChat) == 1, "1 chat handler");
    t.clearHandlers(fm::NetworkMessage::ChannelChat);
    CHECK(t.handlerCount(fm::NetworkMessage::ChannelChat) == 0, "Chat handlers cleared");
    CHECK(t.handlerCount(fm::NetworkMessage::ChannelRPC) == 1, "RPC handler intact");

    t.clearAllHandlers();
    CHECK(t.handlerCount(fm::NetworkMessage::ChannelRPC) == 0, "All handlers cleared");
}

static void test_transport_message_payload() {
    SECTION("NetworkTransport: Message with Payload");
    fm::NetworkTransport a;
    fm::NetworkTransport b;
    a.connect("localhost", 8080);
    b.connect("localhost", 8081);

    auto* ta = static_cast<fm::LoopbackTransport*>(a.transport());
    auto* tb = static_cast<fm::LoopbackTransport*>(b.transport());
    ta->setPeer(tb);
    tb->setPeer(ta);

    std::vector<std::uint8_t> payload = {0xDE, 0xAD, 0xBE, 0xEF};
    fm::NetworkMessage msg(fm::NetworkMessage::ChannelPlayerInput, payload);
    a.send(msg);

    std::vector<std::uint8_t> receivedPayload;
    b.addHandler(fm::NetworkMessage::ChannelPlayerInput,
        [&](const fm::NetworkMessage& m) { receivedPayload = m.payload; });
    b.receive();

    CHECK(receivedPayload == payload, "Payload roundtrips through transport");
}

static void test_transport_two_way() {
    SECTION("NetworkTransport: Two-Way Communication");
    fm::NetworkTransport a;
    fm::NetworkTransport b;
    a.connect("localhost", 8080);
    b.connect("localhost", 8081);

    auto* ta = static_cast<fm::LoopbackTransport*>(a.transport());
    auto* tb = static_cast<fm::LoopbackTransport*>(b.transport());
    ta->setPeer(tb);
    tb->setPeer(ta);

    int receivedByA = 0, receivedByB = 0;
    a.addHandler(fm::NetworkMessage::ChannelChat,
        [&](const fm::NetworkMessage&) { ++receivedByA; });
    b.addHandler(fm::NetworkMessage::ChannelChat,
        [&](const fm::NetworkMessage&) { ++receivedByB; });

    a.sendString(fm::NetworkMessage::ChannelChat, "A to B");
    b.receive();
    CHECK(receivedByB == 1, "B received A's message");

    b.sendString(fm::NetworkMessage::ChannelChat, "B to A");
    a.receive();
    CHECK(receivedByA == 1, "A received B's message");
}

int main() {
    std::printf("=== Networking Step 27f ===\n");

    test_message_defaults();
    test_message_serialize_roundtrip();
    test_message_serialize_channel_high();
    test_message_deserialize_empty();
    test_message_deserialize_short();
    test_message_from_string();
    test_message_invalid_channel();
    test_loopback_connect();
    test_loopback_send_receive();
    test_loopback_disconnect();
    test_loopback_send_no_peer();
    test_transport_connect();
    test_transport_send_receive();
    test_transport_channel_routing();
    test_transport_multiple_handlers_channel();
    test_transport_remove_handler();
    test_transport_send_disconnected();
    test_transport_clear_handlers();
    test_transport_message_payload();
    test_transport_two_way();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
