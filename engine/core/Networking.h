// ============================================================================
// FM Engine — Core: Network Transport Abstraction (Step 27f)
// ----------------------------------------------------------------------------
// A transport-agnostic networking layer for the engine. Provides a
// clean abstraction over TCP/UDP-like transports so the engine can
// support multiplayer without being tied to a specific socket library.
//
//   NetworkMessage   — a serializable message (channel + payload bytes).
//   ITransport       — abstract transport interface (connect, send,
//                      receive, disconnect, poll).
//   LoopbackTransport — in-memory transport for local testing and
//                      single-machine multi-client simulation.
//   NetworkTransport — high-level wrapper around a transport: connect,
//                      send, receive queue, message callbacks,
//                      auto-serialization.
//
// The design is transport-agnostic: a real TCP/WebSocket transport
// can implement ITransport and be dropped in. LoopbackTransport
// enables full testing without network I/O.
//
// No engine systems are modified — this is a new core-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// NetworkMessage — a serializable message
// ============================================================================

// A network message with a channel identifier and an opaque byte payload.
// The channel routes the message to the appropriate handler (e.g.,
// 0 = movement, 1 = chat, 2 = RPC). The payload is serialized bytes
// ready for transmission.
struct NetworkMessage {
    static constexpr std::uint32_t ChannelPlayerInput = 0;
    static constexpr std::uint32_t ChannelChat = 1;
    static constexpr std::uint32_t ChannelRPC = 2;
    static constexpr std::uint32_t ChannelSceneSync = 3;
    static constexpr std::uint32_t ChannelSystem = 4;
    static constexpr std::uint32_t MaxChannels = 16;

    std::uint32_t channel = 0;
    std::vector<std::uint8_t> payload;

    NetworkMessage() = default;
    NetworkMessage(std::uint32_t ch, std::vector<std::uint8_t> data)
        : channel(ch), payload(std::move(data)) {}

    bool isEmpty() const { return payload.empty(); }
    bool isValid() const { return channel < MaxChannels; }

    // Serialize to/from bytes for wire transmission.
    // Layout: [channel:4][payload:N]
    std::vector<std::uint8_t> serialize() const {
        std::vector<std::uint8_t> data;
        data.reserve(4 + payload.size());
        data.push_back(static_cast<std::uint8_t>(channel & 0xFF));
        data.push_back(static_cast<std::uint8_t>((channel >> 8) & 0xFF));
        data.push_back(static_cast<std::uint8_t>((channel >> 16) & 0xFF));
        data.push_back(static_cast<std::uint8_t>((channel >> 24) & 0xFF));
        data.insert(data.end(), payload.begin(), payload.end());
        return data;
    }

    static NetworkMessage deserialize(const std::vector<std::uint8_t>& data) {
        NetworkMessage msg;
        if (data.size() < 4) return msg;
        msg.channel = static_cast<std::uint32_t>(data[0]) |
                      (static_cast<std::uint32_t>(data[1]) << 8) |
                      (static_cast<std::uint32_t>(data[2]) << 16) |
                      (static_cast<std::uint32_t>(data[3]) << 24);
        if (data.size() > 4) {
            msg.payload.assign(data.begin() + 4, data.end());
        }
        return msg;
    }

    // Convenience: create a message from a string payload.
    static NetworkMessage fromString(std::uint32_t ch, const std::string& text) {
        std::vector<std::uint8_t> bytes(text.begin(), text.end());
        return NetworkMessage(ch, std::move(bytes));
    }

    std::string toString() const {
        return std::string(payload.begin(), payload.end());
    }
};

// ============================================================================
// Transport status
// ============================================================================

enum class TransportStatus {
    Disconnected,
    Connecting,
    Connected,
    Disconnecting,
    Error
};

// ============================================================================
// ITransport — abstract transport interface
// ============================================================================

// Abstract transport interface. Implementations handle the actual
// I/O (TCP, UDP, WebSocket, loopback, etc.). The NetworkTransport
// wrapper uses this interface.
class ITransport {
public:
    virtual ~ITransport() = default;

    // Connect to a remote endpoint (host:port as a string).
    virtual bool connect(const std::string& host, std::uint16_t port) = 0;

    // Send a raw byte buffer to the remote endpoint. Returns true on
    // success.
    virtual bool send(const std::vector<std::uint8_t>& data) = 0;

    // Poll for received data. Returns a vector of received byte buffers.
    // Should be called regularly to drain the receive queue.
    virtual std::vector<std::vector<std::uint8_t>> receive() = 0;

    // Disconnect from the remote endpoint.
    virtual void disconnect() = 0;

    // Current connection status.
    virtual TransportStatus status() const = 0;

    // Whether the transport is connected.
    virtual bool isConnected() const { return status() == TransportStatus::Connected; }

    // Human-readable last error message (if any).
    virtual std::string lastError() const { return {}; }

    // A unique identifier for this transport instance.
    virtual std::uint64_t id() const = 0;
};

// ============================================================================
// LoopbackTransport — in-memory transport for testing
// ============================================================================

// An in-memory transport that routes messages between paired endpoints.
// Messages sent to a loopback endpoint are delivered to the paired
// endpoint's receive queue. Enables full networking tests without
// actual socket I/O.
class LoopbackTransport : public ITransport {
public:
    static constexpr std::uint64_t InvalidId = 0;

    explicit LoopbackTransport(std::uint64_t id) : id_(id) {}

    ~LoopbackTransport() override {
        disconnect();
        if (peer_) {
            peer_->peer_ = nullptr;
        }
    }

    bool connect(const std::string&, std::uint16_t) override {
        status_ = TransportStatus::Connected;
        return true;
    }

    bool send(const std::vector<std::uint8_t>& data) override {
        if (!isConnected() || !peer_) {
            return false;
        }
        peer_->receiveQueue_.push(data);
        return true;
    }

    std::vector<std::vector<std::uint8_t>> receive() override {
        std::vector<std::vector<std::uint8_t>> result;
        std::lock_guard<std::mutex> lock(receiveMutex_);
        while (!receiveQueue_.empty()) {
            result.push_back(receiveQueue_.front());
            receiveQueue_.pop();
        }
        return result;
    }

    void disconnect() override {
        status_ = TransportStatus::Disconnected;
        if (peer_) {
            peer_->status_ = TransportStatus::Disconnected;
            peer_->peer_ = nullptr;
            peer_ = nullptr;
        }
    }

    TransportStatus status() const override { return status_; }

    std::uint64_t id() const override { return id_; }

    // ---- Testing helpers ----

    // Pairs this transport with another for message routing.
    void setPeer(LoopbackTransport* peer) { peer_ = peer; peer_->peer_ = this; }

    // Number of messages in the receive queue.
    std::size_t queuedMessageCount() const {
        std::lock_guard<std::mutex> lock(receiveMutex_);
        return receiveQueue_.size();
    }

private:
    std::uint64_t id_;
    TransportStatus status_ = TransportStatus::Disconnected;
    LoopbackTransport* peer_ = nullptr;
    mutable std::mutex receiveMutex_;
    std::queue<std::vector<std::uint8_t>> receiveQueue_;
};

// ============================================================================
// NetworkTransport — high-level transport wrapper
// ============================================================================

// High-level networking wrapper around an ITransport. Provides
// message-level send/receive with channel-based routing and
// callbacks. Owns a transport and manages the message lifecycle.
class NetworkTransport {
public:
    using MessageHandler = std::function<void(const NetworkMessage&)>;

    NetworkTransport() : transport_(std::make_unique<LoopbackTransport>(1)) {}

    explicit NetworkTransport(std::unique_ptr<ITransport> transport)
        : transport_(std::move(transport)) {}

    ~NetworkTransport() = default;

    // ---- Connection ----

    bool connect(const std::string& host, std::uint16_t port) {
        bool ok = transport_->connect(host, port);
        if (ok) {
            status_ = transport_->status();
        } else {
            status_ = TransportStatus::Error;
        }
        return ok;
    }

    void disconnect() {
        transport_->disconnect();
        status_ = TransportStatus::Disconnected;
    }

    bool isConnected() const { return transport_->isConnected(); }
    TransportStatus status() const { return status_; }
    std::string lastError() const { return transport_->lastError(); }

    // ---- Sending ----

    // Sends a message through the transport. Serializes the message
    // and sends the raw bytes.
    bool send(const NetworkMessage& msg) {
        if (!isConnected()) return false;
        auto bytes = msg.serialize();
        return transport_->send(bytes);
    }

    // Sends a string message on a given channel.
    bool sendString(std::uint32_t channel, const std::string& text) {
        return send(NetworkMessage::fromString(channel, text));
    }

    // ---- Receiving ----

    // Polls the transport for incoming messages and dispatches them
    // to the appropriate handler. Returns the number of messages
    // processed.
    std::size_t receive() {
        auto raw = transport_->receive();
        std::size_t count = 0;
        for (const auto& bytes : raw) {
            NetworkMessage msg = NetworkMessage::deserialize(bytes);
            if (!msg.isValid()) continue;

            auto it = handlers_.find(msg.channel);
            if (it != handlers_.end()) {
                for (auto& [id, handler] : it->second) {
                    handler(msg);
                }
            }
            ++count;
        }
        return count;
    }

    // ---- Handlers ----

    // Registers a message handler for a specific channel.
    std::size_t addHandler(std::uint32_t channel, MessageHandler handler) {
        std::lock_guard<std::mutex> lock(handlerMutex_);
        std::size_t id = nextHandlerId_++;
        handlers_[channel].emplace_back(id, std::move(handler));
        return id;
    }

    // Removes a handler by ID.
    bool removeHandler(std::size_t handlerId) {
        std::lock_guard<std::mutex> lock(handlerMutex_);
        for (auto& [ch, handlers] : handlers_) {
            for (auto it = handlers.begin(); it != handlers.end(); ++it) {
                if (it->first == handlerId) {
                    handlers.erase(it);
                    return true;
                }
            }
        }
        return false;
    }

    // Removes all handlers for a channel.
    void clearHandlers(std::uint32_t channel) {
        std::lock_guard<std::mutex> lock(handlerMutex_);
        handlers_.erase(channel);
    }

    // Clears all handlers for all channels.
    void clearAllHandlers() {
        std::lock_guard<std::mutex> lock(handlerMutex_);
        handlers_.clear();
    }

    // Number of handlers for a channel.
    std::size_t handlerCount(std::uint32_t channel) const {
        std::lock_guard<std::mutex> lock(handlerMutex_);
        auto it = handlers_.find(channel);
        return it != handlers_.end() ? it->second.size() : 0;
    }

    // ---- Access ----

    ITransport* transport() { return transport_.get(); }
    std::uint64_t transportId() const { return transport_->id(); }

private:
    std::unique_ptr<ITransport> transport_;
    TransportStatus status_ = TransportStatus::Disconnected;
    std::unordered_map<std::uint32_t,
        std::vector<std::pair<std::size_t, MessageHandler>>> handlers_;
    mutable std::mutex handlerMutex_;
    std::size_t nextHandlerId_ = 1;
};

} // namespace fm
