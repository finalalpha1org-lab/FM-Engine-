// ============================================================================
// FM Engine — Networking RPC & State Sync (Step 28f)
// ----------------------------------------------------------------------------
// A high-level networking layer on top of NetworkTransport (Step 27f)
// that provides:
//
//   NetworkManager   — manages peers, connections, and routes messages
//                      between transport channels
//   RPCRegistry      — registers callable methods that can be invoked
//                      remotely (with serialization of arguments/results)
//   RPCCall          — a serializable RPC call/response message
//   StateSync        — synchronizes named state values between peers
//                      with delta compression and reconciliation
//   NetworkPeer      — represents a connected peer with RPC/state sync
//
// Design:
//   * RPC methods are registered by name with a function that takes
//     a vector of any-typed arguments and returns an any-typed result.
//     Arguments and results are serialized into NetworkMessage payloads.
//   * State sync uses a simple snapshot model: each synced value is
//     tagged with a key, and the full state is sent periodically.
//     Delta sync (only changed values) is supported for efficiency.
//   * The system is transport-agnostic — it works over any ITransport.
//   * LoopbackTransport enables full testing without real network I/O.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "core/Networking.h"

#include <any>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Serialization helpers for RPC arguments
// ============================================================================

// Serialize a vector<any> into a byte payload. We use a simple
// type-tagged encoding: [type_id:4][type_id:4]...[payload...]
namespace rpc_serialization {

inline std::vector<std::uint8_t> serializeArgs(const std::vector<std::any>& args);
inline std::vector<std::any> deserializeArgs(const std::vector<std::uint8_t>& data);

} // namespace rpc_serialization

// ============================================================================
// RPC message types
// ============================================================================

enum class RPCType : std::uint8_t {
    Call,       // requesting a method
    Response,   // response to a call (success or error)
    Notification, // one-way notification (no response)
};

// A serializable RPC call message.
struct RPCMessage {
    RPCType type = RPCType::Call;
    std::uint32_t methodId = 0;      // registered method ID
    std::uint32_t callId = 0;        // unique call identifier
    std::string methodName;          // method name (for debugging)
    std::vector<std::uint8_t> args;  // serialized arguments
    std::vector<std::uint8_t> result; // serialized result (for responses)
    bool success = true;             // success/failure (for responses)
    std::string error;               // error message (for failed responses)

    NetworkMessage toNetworkMessage(std::uint32_t channel) const {
        std::vector<std::uint8_t> payload;
        payload.push_back(static_cast<std::uint8_t>(type));

        // methodId (4 bytes)
        for (int i = 0; i < 4; ++i)
            payload.push_back((static_cast<std::uint64_t>(methodId) >> (i * 8)) & 0xFF);

        // callId (4 bytes)
        for (int i = 0; i < 4; ++i)
            payload.push_back((static_cast<std::uint64_t>(callId) >> (i * 8)) & 0xFF);

        // methodName (length-prefixed string)
        uint32_t nameLen = static_cast<uint32_t>(methodName.size());
        for (int i = 0; i < 4; ++i)
            payload.push_back((static_cast<uint64_t>(nameLen) >> (i * 8)) & 0xFF);
        payload.insert(payload.end(), methodName.begin(), methodName.end());

        // args (length-prefixed)
        uint32_t argsLen = static_cast<uint32_t>(args.size());
        for (int i = 0; i < 4; ++i)
            payload.push_back((static_cast<uint64_t>(argsLen) >> (i * 8)) & 0xFF);
        payload.insert(payload.end(), args.begin(), args.end());

        // success (1 byte)
        payload.push_back(success ? 1 : 0);

        // result/error (length-prefixed)
        const auto& extra = success ? result : std::vector<std::uint8_t>(error.begin(), error.end());
        uint32_t extraLen = static_cast<uint32_t>(extra.size());
        for (int i = 0; i < 4; ++i)
            payload.push_back((static_cast<uint64_t>(extraLen) >> (i * 8)) & 0xFF);
        payload.insert(payload.end(), extra.begin(), extra.end());

        return NetworkMessage(channel, payload);
    }

    static RPCMessage fromNetworkMessage(const NetworkMessage& msg) {
        RPCMessage rpc;
        const auto& data = msg.payload;
        size_t pos = 0;

        rpc.type = static_cast<RPCType>(data[pos++]);

        rpc.methodId = 0;
        for (int i = 0; i < 4; ++i) rpc.methodId |= static_cast<uint32_t>(data[pos++]) << (i * 8);

        rpc.callId = 0;
        for (int i = 0; i < 4; ++i) rpc.callId |= static_cast<uint32_t>(data[pos++]) << (i * 8);

        uint32_t nameLen = 0;
        for (int i = 0; i < 4; ++i) nameLen |= static_cast<uint32_t>(data[pos++]) << (i * 8);
        rpc.methodName.assign(data.begin() + pos, data.begin() + pos + nameLen);
        pos += nameLen;

        uint32_t argsLen = 0;
        for (int i = 0; i < 4; ++i) argsLen |= static_cast<uint32_t>(data[pos++]) << (i * 8);
        rpc.args.assign(data.begin() + pos, data.begin() + pos + argsLen);
        pos += argsLen;

        rpc.success = data[pos++] != 0;

        uint32_t extraLen = 0;
        for (int i = 0; i < 4; ++i) extraLen |= static_cast<uint32_t>(data[pos++]) << (i * 8);
        if (rpc.success) {
            rpc.result.assign(data.begin() + pos, data.begin() + pos + extraLen);
        } else {
            rpc.error.assign(reinterpret_cast<const char*>(&data[pos]), extraLen);
        }
        pos += extraLen;

        return rpc;
    }
};

// ============================================================================
// RPCRegistry — registers callable methods for remote invocation
// ============================================================================

class RPCRegistry {
public:
    using RPCFunction = std::function<std::any(std::vector<std::any>)>;

    // Register a method with a name and function. Returns the method ID.
    std::uint32_t registerMethod(const std::string& name, RPCFunction fn);

    // Check if a method is registered
    bool hasMethod(const std::string& name) const;
    bool hasMethod(std::uint32_t id) const;

    // Get method info by name or ID
    std::uint32_t getMethodId(const std::string& name) const;
    std::string getMethodName(std::uint32_t id) const;

    // Invoke a method by ID
    std::any invoke(std::uint32_t id, std::vector<std::any> args);

    // Get the number of registered methods
    size_t methodCount() const { return methods_.size(); }

    // Get all registered method names
    std::vector<std::string> getMethodNames() const;

private:
    struct MethodEntry {
        std::string name;
        RPCFunction fn;
    };
    std::unordered_map<std::uint32_t, MethodEntry> methods_;
    std::unordered_map<std::string, std::uint32_t> nameToId_;
    std::uint32_t nextId_ = 1;
};

// ============================================================================
// StateSync — synchronizes named state values between peers
// ============================================================================

class StateSync {
public:
    // A single synced state value
    struct StateEntry {
        std::string key;
        std::vector<std::uint8_t> data;
        std::uint64_t version = 0;
    };

    using StateUpdateCallback = std::function<void(const std::string& key,
                                                    const std::vector<std::uint8_t>& data,
                                                    std::uint64_t version)>;

    // Set a state value (locally)
    void setState(const std::string& key, const std::vector<std::uint8_t>& data);

    // Get a state value
    const std::vector<std::uint8_t>& getState(const std::string& key) const;
    bool hasState(const std::string& key) const;

    // Get all state values (for snapshot)
    std::vector<StateEntry> snapshot() const;

    // Apply a state snapshot (from remote)
    void applySnapshot(const std::vector<StateEntry>& entries);

    // Get the changed entries (for delta sync)
    std::vector<StateEntry> changedSince(std::uint64_t lastSyncVersion) const;

    // Get the current sync version
    std::uint64_t getVersion() const { return version_; }

    // Set the callback for when state is updated remotely
    void setUpdateCallback(StateUpdateCallback cb) { onUpdate_ = std::move(cb); }

    // Get the number of synced values
    size_t valueCount() const { return states_.size(); }

    // Get all state keys
    std::vector<std::string> getKeys() const;

    // Clear all state
    void clear();

private:
    std::unordered_map<std::string, StateEntry> states_;
    std::uint64_t version_ = 0;
    StateUpdateCallback onUpdate_;
};

// ============================================================================
// NetworkManager — high-level networking with RPC and state sync
// ============================================================================

class NetworkManager {
public:
    using RPCResponseCallback = std::function<void(std::any result, bool success,
                                                    const std::string& error)>;

    NetworkManager();

    // Get the underlying transport
    NetworkTransport& transport() { return transport_; }

    // Get the RPC registry
    RPCRegistry& rpc() { return rpc_; }

    // Get the state sync
    StateSync& stateSync() { return stateSync_; }

    // Connect to a peer transport
    bool connectTo(NetworkTransport& peer);

    // Disconnect from all peers
    void disconnectAll();

    // Check if connected to any peers
    bool isConnected() const;

    // Get the number of connected peers
    size_t peerCount() const;

    // ---- RPC ----
    // Call a remote method. The callback is invoked when the response
    // arrives. Returns the call ID for cancellation.
    std::uint32_t callRPC(const std::string& methodName,
                          std::vector<std::any> args,
                          RPCResponseCallback callback = nullptr);

    // Send a one-way notification (no response expected)
    void notifyRPC(const std::string& methodName,
                   std::vector<std::any> args);

    // Cancel a pending RPC call
    void cancelRPC(std::uint32_t callId);

    // ---- State Sync ----
    // Send a state snapshot to all peers
    void sendStateSnapshot();

    // Send a delta state update to all peers
    void sendStateDelta();

    // Poll for incoming messages (call from the game loop)
    void poll();

    // Get the next call ID
    std::uint32_t getNextCallId() { return nextCallId_++; }

private:
    void handleMessage(const NetworkMessage& msg);
    void handleRPCMessage(const RPCMessage& rpc);
    void handleStateMessage(const NetworkMessage& msg);

    NetworkTransport transport_;
    RPCRegistry rpc_;
    StateSync stateSync_;

    std::vector<NetworkTransport*> peers_;
    std::unordered_map<std::uint32_t, RPCResponseCallback> pendingCalls_;
    std::uint32_t nextCallId_ = 1;

    // State sync message channel
    static constexpr std::uint32_t kChannelRPC = NetworkMessage::ChannelRPC;
    static constexpr std::uint32_t kChannelState = NetworkMessage::ChannelSceneSync;
};

} // namespace fm
