// ============================================================================
// FM Engine — Network Transport Tests (Step 31a)
// ----------------------------------------------------------------------------
// Unit tests for UDPTransport and TCPTransport using real POSIX sockets
// on loopback (127.0.0.1). Tests cover connection, send/receive, framing,
// and integration with NetworkTransport.
//
// License: MIT / FM Engine.
// ============================================================================
#include "core/NetworkTransports.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

// Helper: send a message through a transport and verify receipt.
static void test_udp_send_receive() {
    std::printf("-- UDP Send/Receive --\n");

    fm::UDPTransport sender;
    fm::UDPTransport receiver;

    // Bind receiver to an ephemeral port.
    CHECK(receiver.bind(0));
    std::uint16_t receiverPort = receiver.localPort();
    CHECK(receiverPort != 0);

    // Connect sender to receiver's port.
    CHECK(sender.connect("127.0.0.1", receiverPort));
    CHECK(sender.isConnected());

    // Send a message.
    std::vector<std::uint8_t> data = {1, 2, 3, 4, 5};
    CHECK(sender.send(data));

    // Receive on the other end.
    auto received = receiver.receive();
    CHECK(received.size() == 1);
    CHECK(received[0] == data);

    sender.disconnect();
    receiver.disconnect();
}

// ============================================================================
// UDP: multiple messages
// ============================================================================
static void test_udp_multiple_messages() {
    std::printf("-- UDP Multiple Messages --\n");

    fm::UDPTransport sender;
    fm::UDPTransport receiver;

    CHECK(receiver.bind(0));
    std::uint16_t port = receiver.localPort();
    CHECK(sender.connect("127.0.0.1", port));

    for (int i = 0; i < 5; ++i) {
        std::vector<std::uint8_t> msg = {static_cast<std::uint8_t>(i)};
        CHECK(sender.send(msg));
    }

    auto received = receiver.receive();
    CHECK(received.size() == 5);
    for (std::size_t i = 0; i < received.size(); ++i) {
        CHECK(received[i].size() == 1);
        CHECK(received[i][0] == static_cast<std::uint8_t>(i));
    }

    sender.disconnect();
    receiver.disconnect();
}

// ============================================================================
// UDP: sendTo (peer-to-peer without pre-connected remote)
// ============================================================================
static void test_udp_send_to() {
    std::printf("-- UDP sendTo --\n");

    fm::UDPTransport sender;
    fm::UDPTransport receiver;

    CHECK(receiver.bind(0));
    std::uint16_t port = receiver.localPort();

    // Don't connect sender; use sendTo directly.
    std::vector<std::uint8_t> data = {42, 43, 44};
    CHECK(sender.sendTo("127.0.0.1", port, data));

    auto received = receiver.receive();
    CHECK(received.size() == 1);
    CHECK(received[0] == data);

    receiver.disconnect();
}

// ============================================================================
// TCP: connection and send/receive
// ============================================================================
static void test_tcp_send_receive() {
    std::printf("-- TCP Send/Receive --\n");

    fm::TCPTransport listener;
    CHECK(listener.listen(0, 4));
    std::uint16_t port = listener.localPort();
    CHECK(port != 0);

    fm::TCPTransport client;
    // Wait briefly for listener to be ready, then connect.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(client.connect("127.0.0.1", port));
    CHECK(client.isConnected());

    // Accept the connection on the listener.
    int clientFd = listener.accept();
    CHECK(clientFd >= 0);

    // Now send a message from client to listener.
    std::vector<std::uint8_t> data = {10, 20, 30, 40};
    CHECK(client.send(data));

    auto received = listener.receive();
    CHECK(received.size() == 1);
    CHECK(received[0] == data);

    // Send back.
    std::vector<std::uint8_t> reply = {99, 98, 97};
    CHECK(listener.send(reply));

    auto gotReply = client.receive();
    CHECK(gotReply.size() == 1);
    CHECK(gotReply[0] == reply);

    client.disconnect();
    listener.disconnect();
}

// ============================================================================
// TCP: framing (large messages split across recv)
// ============================================================================
static void test_tcp_framing() {
    std::printf("-- TCP Framing --\n");

    fm::TCPTransport listener;
    CHECK(listener.listen(0, 4));
    std::uint16_t port = listener.localPort();

    fm::TCPTransport client;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(client.connect("127.0.0.1", port));
    CHECK(listener.accept() >= 0);

    // Send a large message that may span multiple recv calls.
    std::vector<std::uint8_t> largeData(10000, 0xAB);
    CHECK(client.send(largeData));

    auto received = listener.receive();
    // TCP framing should reassemble into exactly one message.
    CHECK(received.size() == 1);
    CHECK(received[0].size() == largeData.size());
    CHECK(received[0] == largeData);

    // Send multiple messages.
    for (int i = 0; i < 3; ++i) {
        std::vector<std::uint8_t> msg = {static_cast<std::uint8_t>(i),
                                         static_cast<std::uint8_t>(i + 1)};
        CHECK(client.send(msg));
    }

    auto multi = listener.receive();
    CHECK(multi.size() == 3);

    client.disconnect();
    listener.disconnect();
}

// ============================================================================
// TCP: message with NetworkMessage serialization
// ============================================================================
static void test_tcp_network_message() {
    std::printf("-- TCP NetworkMessage --\n");

    fm::TCPTransport listener;
    CHECK(listener.listen(0, 4));
    std::uint16_t port = listener.localPort();

    fm::TCPTransport client;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(client.connect("127.0.0.1", port));
    CHECK(listener.accept() >= 0);

    // Send a NetworkMessage.
    fm::NetworkMessage msg(fm::NetworkMessage::ChannelChat,
                           std::vector<std::uint8_t>{'h', 'i'});
    auto bytes = msg.serialize();
    CHECK(client.send(bytes));

    auto received = listener.receive();
    CHECK(received.size() == 1);
    auto decoded = fm::NetworkMessage::deserialize(received[0]);
    CHECK(decoded.channel == fm::NetworkMessage::ChannelChat);
    CHECK(decoded.payload == msg.payload);
    CHECK(decoded.toString() == "hi");

    client.disconnect();
    listener.disconnect();
}

// ============================================================================
// UDP: NetworkMessage serialization
// ============================================================================
static void test_udp_network_message() {
    std::printf("-- UDP NetworkMessage --\n");

    fm::UDPTransport sender;
    fm::UDPTransport receiver;

    CHECK(receiver.bind(0));
    std::uint16_t port = receiver.localPort();
    CHECK(sender.connect("127.0.0.1", port));

    fm::NetworkMessage msg(fm::NetworkMessage::ChannelPlayerInput,
                           std::vector<std::uint8_t>{1, 0, 0, 1});
    auto bytes = msg.serialize();
    CHECK(sender.send(bytes));

    auto received = receiver.receive();
    CHECK(received.size() == 1);
    auto decoded = fm::NetworkMessage::deserialize(received[0]);
    CHECK(decoded.channel == fm::NetworkMessage::ChannelPlayerInput);
    CHECK(decoded.payload == msg.payload);

    sender.disconnect();
    receiver.disconnect();
}

// ============================================================================
// NetworkTransport integration with UDP
// ============================================================================
static void test_network_transport_udp() {
    std::printf("-- NetworkTransport + UDP --\n");

    // Create the receiver's NetworkTransport with a UDP transport, bind it.
    auto udpListener = std::make_unique<fm::UDPTransport>();
    udpListener->bind(0);
    fm::NetworkTransport netReceiver(std::move(udpListener));

    // Get the port the receiver is bound to.
    std::uint16_t port = static_cast<fm::UDPTransport*>(netReceiver.transport())
                             ->localPort();
    CHECK(port != 0);

    // Create the sender's NetworkTransport with a UDP transport, connect it.
    auto udpSender = std::make_unique<fm::UDPTransport>();
    udpSender->connect("127.0.0.1", port);
    fm::NetworkTransport netSender(std::move(udpSender));

    // Register a handler on the receiver.
    int receivedChannel = -1;
    std::string receivedText;
    netReceiver.addHandler(fm::NetworkMessage::ChannelChat,
        [&](const fm::NetworkMessage& m) {
            receivedChannel = static_cast<int>(m.channel);
            receivedText = m.toString();
        });

    // Send a string message.
    CHECK(netSender.sendString(fm::NetworkMessage::ChannelChat, "hello udp"));

    // Receive.
    std::size_t count = netReceiver.receive();
    CHECK(count == 1);
    CHECK(receivedChannel == static_cast<int>(fm::NetworkMessage::ChannelChat));
    CHECK(receivedText == "hello udp");

    netSender.disconnect();
    netReceiver.disconnect();
}

// ============================================================================
// NetworkTransport integration with TCP
// ============================================================================
static void test_network_transport_tcp() {
    std::printf("-- NetworkTransport + TCP --\n");

    // TCP listener.
    auto tcpListener = std::make_unique<fm::TCPTransport>();
    tcpListener->listen(0, 4);
    std::uint16_t port = tcpListener->localPort();

    fm::NetworkTransport netReceiver(std::move(tcpListener));

    // TCP client.
    auto tcpClient = std::make_unique<fm::TCPTransport>();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    tcpClient->connect("127.0.0.1", port);
    fm::NetworkTransport netSender(std::move(tcpClient));

    // Accept on the listener side. We need to access the raw transport.
    // Since we wrapped it in NetworkTransport, we access via transport().
    auto* tcpListenerRaw = static_cast<fm::TCPTransport*>(netReceiver.transport());
    int clientFd = tcpListenerRaw->accept();
    CHECK(clientFd >= 0);

    // Register handler.
    std::string receivedText;
    netReceiver.addHandler(fm::NetworkMessage::ChannelRPC,
        [&](const fm::NetworkMessage& m) {
            receivedText = m.toString();
        });

    // Send and receive.
    CHECK(netSender.sendString(fm::NetworkMessage::ChannelRPC, "rpc call"));
    std::size_t count = netReceiver.receive();
    CHECK(count == 1);
    CHECK(receivedText == "rpc call");

    netSender.disconnect();
    netReceiver.disconnect();
}

// ============================================================================
// Disconnect behavior
// ============================================================================
static void test_disconnect() {
    std::printf("-- Disconnect --\n");

    fm::UDPTransport udp;
    CHECK(udp.bind(0));
    CHECK(udp.connect("127.0.0.1", 9999));
    CHECK(udp.isConnected());

    udp.disconnect();
    CHECK(!udp.isConnected());
    CHECK(udp.status() == fm::TransportStatus::Disconnected);

    fm::TCPTransport tcp;
    tcp.listen(0, 1);
    std::uint16_t port = tcp.localPort();

    fm::TCPTransport client;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    client.connect("127.0.0.1", port);
    tcp.accept();

    CHECK(client.isConnected());
    client.disconnect();
    CHECK(!client.isConnected());

    tcp.disconnect();
    CHECK(!tcp.isConnected());
}

// ============================================================================
// Send without connection
// ============================================================================
static void test_send_disconnected() {
    std::printf("-- Send When Disconnected --\n");

    fm::UDPTransport udp;
    CHECK(!udp.isConnected());
    std::vector<std::uint8_t> data = {1, 2, 3};
    CHECK(!udp.send(data));

    fm::TCPTransport tcp;
    CHECK(!tcp.isConnected());
    CHECK(!tcp.send(data));
}

int main() {
    std::printf("=== Network Transport Tests (Step 31a) ===\n\n");

    test_udp_send_receive();
    test_udp_multiple_messages();
    test_udp_send_to();
    test_udp_network_message();
    test_tcp_send_receive();
    test_tcp_framing();
    test_tcp_network_message();
    test_network_transport_udp();
    test_network_transport_tcp();
    test_disconnect();
    test_send_disconnected();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
