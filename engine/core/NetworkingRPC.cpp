// ============================================================================
// FM Engine — Networking RPC & State Sync Implementation (Step 28f)
// ============================================================================

#include "NetworkingRPC.h"

#include <cstring>
#include <iostream>

namespace fm {

// ============================================================================
// Serialization helpers
// ============================================================================

namespace rpc_serialization {

// Simple type-tagged serialization for basic types.
// Encoding: [type_id:1][data...]
//   1 = int32, 2 = float32, 3 = string, 4 = bool, 5 = double

inline std::vector<std::uint8_t> serializeValue(const std::any& val) {
    std::vector<std::uint8_t> out;

    if (val.type() == typeid(int)) {
        out.push_back(1);
        int v = std::any_cast<int>(val);
        for (int i = 0; i < 4; ++i) out.push_back((static_cast<uint64_t>(v) >> (i * 8)) & 0xFF);
    } else if (val.type() == typeid(float)) {
        out.push_back(2);
        float v = std::any_cast<float>(val);
        out.resize(5);
        std::memcpy(out.data() + 1, &v, 4);
    } else if (val.type() == typeid(double)) {
        out.push_back(5);
        double v = std::any_cast<double>(val);
        out.resize(9);
        std::memcpy(out.data() + 1, &v, 8);
    } else if (val.type() == typeid(std::string)) {
        out.push_back(3);
        std::string v = std::any_cast<std::string>(val);
        uint32_t len = static_cast<uint32_t>(v.size());
        for (int i = 0; i < 4; ++i) out.push_back((static_cast<uint64_t>(len) >> (i * 8)) & 0xFF);
        out.insert(out.end(), v.begin(), v.end());
    } else if (val.type() == typeid(bool)) {
        out.push_back(4);
        out.push_back(std::any_cast<bool>(val) ? 1 : 0);
    }

    return out;
}

inline std::any deserializeValue(const std::vector<std::uint8_t>& data, size_t& pos) {
    if (pos >= data.size()) return std::any();

    std::uint8_t type = data[pos++];
    switch (type) {
        case 1: {  // int32
            int v = 0;
            for (int i = 0; i < 4; ++i) v |= static_cast<int>(data[pos++]) << (i * 8);
            return std::any(v);
        }
        case 2: {  // float32
            float v;
            std::memcpy(&v, data.data() + pos, 4);
            pos += 4;
            return std::any(v);
        }
        case 5: {  // double
            double v;
            std::memcpy(&v, data.data() + pos, 8);
            pos += 8;
            return std::any(v);
        }
        case 3: {  // string
            uint32_t len = 0;
            for (int i = 0; i < 4; ++i) len |= static_cast<uint32_t>(data[pos++]) << (i * 8);
            std::string v(data.begin() + pos, data.begin() + pos + len);
            pos += len;
            return std::any(v);
        }
        case 4: {  // bool
            bool v = data[pos++] != 0;
            return std::any(v);
        }
    }
    return std::any();
}

inline std::vector<std::uint8_t> serializeArgs(const std::vector<std::any>& args) {
    std::vector<std::uint8_t> out;
    uint32_t count = static_cast<uint32_t>(args.size());
    for (int i = 0; i < 4; ++i) out.push_back((static_cast<uint64_t>(count) >> (i * 8)) & 0xFF);

    for (const auto& arg : args) {
        std::vector<std::uint8_t> encoded = serializeValue(arg);
        uint32_t len = static_cast<uint32_t>(encoded.size());
        for (int i = 0; i < 4; ++i) out.push_back((static_cast<uint64_t>(len) >> (i * 8)) & 0xFF);
        out.insert(out.end(), encoded.begin(), encoded.end());
    }
    return out;
}

inline std::vector<std::any> deserializeArgs(const std::vector<std::uint8_t>& data) {
    std::vector<std::any> args;
    size_t pos = 0;

    if (pos + 4 > data.size()) return args;

    uint32_t count = 0;
    for (int i = 0; i < 4; ++i) count |= static_cast<uint32_t>(data[pos++]) << (i * 8);

    for (uint32_t i = 0; i < count; ++i) {
        if (pos + 4 > data.size()) break;
        uint32_t len = 0;
        for (int j = 0; j < 4; ++j) len |= static_cast<uint32_t>(data[pos++]) << (j * 8);
        if (pos + len > data.size()) break;
        args.push_back(deserializeValue(data, pos));
    }

    return args;
}

} // namespace rpc_serialization

// ============================================================================
// RPCRegistry
// ============================================================================

std::uint32_t RPCRegistry::registerMethod(const std::string& name, RPCFunction fn) {
    std::uint32_t id = nextId_++;
    methods_[id] = {name, std::move(fn)};
    nameToId_[name] = id;
    return id;
}

bool RPCRegistry::hasMethod(const std::string& name) const {
    return nameToId_.find(name) != nameToId_.end();
}

bool RPCRegistry::hasMethod(std::uint32_t id) const {
    return methods_.find(id) != methods_.end();
}

std::uint32_t RPCRegistry::getMethodId(const std::string& name) const {
    auto it = nameToId_.find(name);
    return it != nameToId_.end() ? it->second : 0;
}

std::string RPCRegistry::getMethodName(std::uint32_t id) const {
    auto it = methods_.find(id);
    return it != methods_.end() ? it->second.name : "";
}

std::any RPCRegistry::invoke(std::uint32_t id, std::vector<std::any> args) {
    auto it = methods_.find(id);
    if (it == methods_.end()) {
        return std::any();
    }
    try {
        return it->second.fn(std::move(args));
    } catch (const std::exception& e) {
        std::cerr << "RPCRegistry: Method " << it->second.name << " threw: " << e.what() << "\n";
        return std::any();
    }
}

std::vector<std::string> RPCRegistry::getMethodNames() const {
    std::vector<std::string> names;
    names.reserve(methods_.size());
    for (const auto& [id, entry] : methods_) {
        names.push_back(entry.name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

// ============================================================================
// StateSync
// ============================================================================

void StateSync::setState(const std::string& key, const std::vector<std::uint8_t>& data) {
    StateEntry entry;
    entry.key = key;
    entry.data = data;
    entry.version = ++version_;

    auto it = states_.find(key);
    if (it != states_.end()) {
        it->second = entry;
    } else {
        states_[key] = entry;
    }
}

const std::vector<std::uint8_t>& StateSync::getState(const std::string& key) const {
    static const std::vector<std::uint8_t> empty;
    auto it = states_.find(key);
    return it != states_.end() ? it->second.data : empty;
}

bool StateSync::hasState(const std::string& key) const {
    return states_.find(key) != states_.end();
}

std::vector<StateSync::StateEntry> StateSync::snapshot() const {
    std::vector<StateEntry> result;
    result.reserve(states_.size());
    for (const auto& [key, entry] : states_) {
        result.push_back(entry);
    }
    return result;
}

void StateSync::applySnapshot(const std::vector<StateEntry>& entries) {
    for (const auto& entry : entries) {
        states_[entry.key] = entry;
        if (onUpdate_) onUpdate_(entry.key, entry.data, entry.version);
    }
    // Update version to max of all entries
    for (const auto& entry : entries) {
        version_ = std::max(version_, entry.version);
    }
}

std::vector<StateSync::StateEntry> StateSync::changedSince(std::uint64_t lastSyncVersion) const {
    std::vector<StateEntry> result;
    for (const auto& [key, entry] : states_) {
        if (entry.version > lastSyncVersion) {
            result.push_back(entry);
        }
    }
    return result;
}

std::vector<std::string> StateSync::getKeys() const {
    std::vector<std::string> keys;
    keys.reserve(states_.size());
    for (const auto& [key, entry] : states_) {
        keys.push_back(key);
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

void StateSync::clear() {
    states_.clear();
    version_ = 0;
}

// ============================================================================
// NetworkManager
// ============================================================================

NetworkManager::NetworkManager() {
    // Register message handlers on the transport
    transport_.addHandler(kChannelRPC, [this](const NetworkMessage& msg) {
        handleMessage(msg);
    });
    transport_.addHandler(kChannelState, [this](const NetworkMessage& msg) {
        handleMessage(msg);
    });
}

bool NetworkManager::connectTo(NetworkTransport& peer) {
    // Connect our transport to the peer's transport
    if (transport_.isConnected()) {
        std::cerr << "NetworkManager: Already connected, cannot connect to another\n";
        return false;
    }

    // Get the underlying transports and connect them
    auto* ourTransport = transport_.transport();
    auto* peerTransport = peer.transport();

    if (auto* loop = dynamic_cast<LoopbackTransport*>(ourTransport)) {
        if (auto* peerLoop = dynamic_cast<LoopbackTransport*>(peerTransport)) {
            loop->connect("loopback", 0);
            peerLoop->connect("loopback", 0);
            loop->setPeer(peerLoop);
            peers_.push_back(&peer);
            return true;
        }
    }

    std::cerr << "NetworkManager: Cannot connect to peer (transport mismatch)\n";
    return false;
}

void NetworkManager::disconnectAll() {
    auto* loop = dynamic_cast<LoopbackTransport*>(transport_.transport());
    if (loop) {
        loop->disconnect();
    }
    peers_.clear();
    transport_.disconnect();
    pendingCalls_.clear();
}

bool NetworkManager::isConnected() const {
    return transport_.isConnected();
}

size_t NetworkManager::peerCount() const {
    return peers_.size();
}

std::uint32_t NetworkManager::callRPC(const std::string& methodName,
                                       std::vector<std::any> args,
                                       RPCResponseCallback callback) {
    // The method may be registered on the remote peer, not locally.
    // Resolve the ID locally if available; otherwise send 0 and let
    // the server resolve by name.
    std::uint32_t methodId = rpc_.getMethodId(methodName);

    std::uint32_t callId = getNextCallId();

    RPCMessage rpc;
    rpc.type = RPCType::Call;
    rpc.methodId = methodId;
    rpc.callId = callId;
    rpc.methodName = methodName;
    rpc.args = rpc_serialization::serializeArgs(args);

    if (callback) {
        pendingCalls_[callId] = std::move(callback);
    }

    // Send to all peers
    NetworkMessage msg = rpc.toNetworkMessage(kChannelRPC);
    transport_.send(msg);

    return callId;
}

void NetworkManager::notifyRPC(const std::string& methodName,
                               std::vector<std::any> args) {
    // Method may be registered on the remote peer, not locally
    std::uint32_t methodId = rpc_.getMethodId(methodName);

    RPCMessage rpc;
    rpc.type = RPCType::Notification;
    rpc.methodId = methodId;
    rpc.callId = 0;
    rpc.methodName = methodName;
    rpc.args = rpc_serialization::serializeArgs(args);

    NetworkMessage msg = rpc.toNetworkMessage(kChannelRPC);
    transport_.send(msg);
}

void NetworkManager::cancelRPC(std::uint32_t callId) {
    pendingCalls_.erase(callId);
}

void NetworkManager::sendStateSnapshot() {
    auto snap = stateSync_.snapshot();

    // Serialize the snapshot
    std::vector<std::uint8_t> payload;
    uint32_t count = static_cast<uint32_t>(snap.size());
    for (int i = 0; i < 4; ++i) payload.push_back((static_cast<uint64_t>(count) >> (i * 8)) & 0xFF);

    for (const auto& entry : snap) {
        uint32_t keyLen = static_cast<uint32_t>(entry.key.size());
        for (int i = 0; i < 4; ++i) payload.push_back((static_cast<uint64_t>(keyLen) >> (i * 8)) & 0xFF);
        payload.insert(payload.end(), entry.key.begin(), entry.key.end());

        uint32_t dataLen = static_cast<uint32_t>(entry.data.size());
        for (int i = 0; i < 4; ++i) payload.push_back((static_cast<uint64_t>(dataLen) >> (i * 8)) & 0xFF);
        payload.insert(payload.end(), entry.data.begin(), entry.data.end());

        // version (8 bytes)
        for (int i = 0; i < 8; ++i) payload.push_back((static_cast<uint64_t>(entry.version) >> (i * 8)) & 0xFF);
    }

    NetworkMessage msg(kChannelState, payload);
    transport_.send(msg);
}

void NetworkManager::sendStateDelta() {
    auto delta = stateSync_.changedSince(0);
    if (delta.empty()) return;
    sendStateSnapshot();
}

void NetworkManager::poll() {
    transport_.receive();
}

void NetworkManager::handleMessage(const NetworkMessage& msg) {
    if (msg.channel == kChannelRPC) {
        handleRPCMessage(RPCMessage::fromNetworkMessage(msg));
    } else if (msg.channel == kChannelState) {
        handleStateMessage(msg);
    }
}

void NetworkManager::handleRPCMessage(const RPCMessage& rpc) {
    if (rpc.type == RPCType::Call || rpc.type == RPCType::Notification) {
        // Resolve method by name if ID is 0 (not known locally)
        std::uint32_t methodId = rpc.methodId;
        if (methodId == 0 && !rpc.methodName.empty()) {
            methodId = rpc_.getMethodId(rpc.methodName);
        }

        // Invoke the local method and respond
        std::vector<std::any> args = rpc_serialization::deserializeArgs(rpc.args);
        std::any result = rpc_.invoke(methodId, args);

        if (rpc.type == RPCType::Call) {
            RPCMessage response;
            response.type = RPCType::Response;
            response.methodId = methodId;
            response.callId = rpc.callId;
            response.methodName = rpc.methodName;
            response.success = true;
            // Serialize the result
            if (result.has_value()) {
                response.result = rpc_serialization::serializeValue(result);
            }

            NetworkMessage msg = response.toNetworkMessage(kChannelRPC);
            transport_.send(msg);
        }
    } else if (rpc.type == RPCType::Response) {
        // Find the pending callback
        auto it = pendingCalls_.find(rpc.callId);
        if (it != pendingCalls_.end()) {
            std::any result;
            if (rpc.success && !rpc.result.empty()) {
                // The result is a single serialized value
                size_t pos = 0;
                result = rpc_serialization::deserializeValue(rpc.result, pos);
            }
            it->second(result, rpc.success, rpc.error);
            pendingCalls_.erase(it);
        }
    }
}

void NetworkManager::handleStateMessage(const NetworkMessage& msg) {
    const auto& data = msg.payload;
    size_t pos = 0;

    // Read count
    uint32_t count = 0;
    for (int i = 0; i < 4; ++i) count |= static_cast<uint32_t>(data[pos++]) << (i * 8);

    std::vector<StateSync::StateEntry> entries;
    for (uint32_t i = 0; i < count; ++i) {
        // Read key
        uint32_t keyLen = 0;
        for (int j = 0; j < 4; ++j) keyLen |= static_cast<uint32_t>(data[pos++]) << (j * 8);
        std::string key(data.begin() + pos, data.begin() + pos + keyLen);
        pos += keyLen;

        // Read data
        uint32_t dataLen = 0;
        for (int j = 0; j < 4; ++j) dataLen |= static_cast<uint32_t>(data[pos++]) << (j * 8);
        std::vector<std::uint8_t> entryData(data.begin() + pos, data.begin() + pos + dataLen);
        pos += dataLen;

        // Read version
        std::uint64_t version = 0;
        for (int j = 0; j < 8; ++j) version |= static_cast<std::uint64_t>(data[pos++]) << (j * 8);

        StateSync::StateEntry entry;
        entry.key = key;
        entry.data = entryData;
        entry.version = version;
        entries.push_back(entry);
    }

    stateSync_.applySnapshot(entries);
}

} // namespace fm
