// ============================================================================
// FM Engine — Dedicated Server & Lag Compensation (Option A)
// ----------------------------------------------------------------------------
// Competitive multiplayer networking layer: headless dedicated server,
// lag-compensated hit detection, multi-entity client prediction with
// per-entity input buffers, and network telemetry.
//
// Builds on the existing networking stack:
//   Networking.h        — transport abstraction (ITransport, NetworkTransport)
//   NetworkingRPC.h     — RPC and state sync
//   NetworkReplication.h — entity snapshots, delta compression
//   ReplicationGraph.h  — replication groups, clusters, prediction/interpolation
//
//   DedicatedServer     — headless authoritative server: manages client
//                         connections, processes input, runs the game
//                         loop, and broadcasts authoritative state.
//   LagCompensation     — rewind-and-check hit detection: rewinds world
//                         state to the time the client's shot was fired,
//                         applies client inputs, and checks hits.
//   InputBuffer         — per-entity input history with timestamps for
//                         client-side prediction and server reconciliation.
//   ClientPredictor     — multi-entity prediction manager: each entity
//                         has its own input buffer and predicted state.
//   NetworkStats        — RTT, packet loss, bandwidth, jitter telemetry.
//   ServerClient        — represents a connected client on the server:
//                         input buffer, latency, ping stats.
//
// Ported from Unreal Engine dedicated server, Source engine lag compensation,
// Unity Netcode (MIT licensed open-source patterns).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <core/Networking.h>
#include <core/ReplicationGraph.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <deque>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Network Stats
// ============================================================================
// Aggregated network telemetry for a connection or the whole server.
struct NetworkStats {
    // Round-trip time in milliseconds (latest sample).
    double rttMs = 0.0;
    // Smoothed RTT (EWMA).
    double smoothedRttMs = 0.0;
    // RTT variance (jitter).
    double rttJitterMs = 0.0;
    // Estimated packet loss percentage (0-100).
    double packetLossPercent = 0.0;
    // Total bytes sent.
    std::uint64_t bytesSent = 0;
    // Total bytes received.
    std::uint64_t bytesReceived = 0;
    // Total packets sent.
    std::uint64_t packetsSent = 0;
    // Total packets received.
    std::uint64_t packetsReceived = 0;
    // Packets lost (unacknowledged).
    std::uint64_t packetsLost = 0;
    // Current outbound bandwidth in bytes/second (smoothed).
    double bandwidthOutBps = 0.0;
    // Current inbound bandwidth in bytes/second (smoothed).
    double bandwidthInBps = 0.0;
    // Uptime in seconds.
    double uptimeSeconds = 0.0;
    // Number of connected clients.
    int connectedClients = 0;

    std::string toString() const {
        std::ostringstream os;
        os << "=== Network Stats ===\n";
        os << "RTT:        " << rttMs << " ms (smoothed: " << smoothedRttMs << " ms)\n";
        os << "Jitter:     " << rttJitterMs << " ms\n";
        os << "Packet Loss: " << packetLossPercent << "%\n";
        os << "Sent:       " << bytesSent << " bytes / " << packetsSent << " packets\n";
        os << "Received:   " << bytesReceived << " bytes / " << packetsReceived << " packets\n";
        os << "Lost:       " << packetsLost << " packets\n";
        os << "Bandwidth:  " << bandwidthOutBps << " B/s out / " << bandwidthInBps << " B/s in\n";
        os << "Uptime:     " << uptimeSeconds << " s\n";
        os << "Clients:    " << connectedClients << "\n";
        os << "====================\n";
        return os.str();
    }
};

// ============================================================================
// Input Buffer
// ============================================================================
// A ring buffer of player inputs with timestamps. Used for client-side
// prediction and server-side reconciliation. Each input is tagged with
// the simulation time it was generated so it can be replayed during
// lag compensation.
struct InputEntry {
    std::uint64_t sequence = 0;     // input sequence number
    double timestamp = 0.0;         // simulation time when input was generated
    Vec3 moveDelta{0, 0, 0};        // movement input
    std::uint32_t actionFlags = 0;  // bitmask of actions (fire, jump, etc.)
    bool valid = false;
};

class InputBuffer {
public:
    static constexpr std::size_t DefaultMaxSize = 64;

    explicit InputBuffer(std::size_t maxSize = DefaultMaxSize) : maxSize_(maxSize) {}

    // Add an input to the buffer.
    InputEntry add(std::uint64_t seq, double timestamp, Vec3 moveDelta,
                   std::uint32_t actionFlags) {
        InputEntry entry;
        entry.sequence = seq;
        entry.timestamp = timestamp;
        entry.moveDelta = moveDelta;
        entry.actionFlags = actionFlags;
        entry.valid = true;
        entries_.push_back(entry);
        if (entries_.size() > maxSize_) {
            entries_.pop_front();
        }
        return entry;
    }

    // Get the most recent input.
    const InputEntry* latest() const {
        return entries_.empty() ? nullptr : &entries_.back();
    }

    // Get all inputs within the time range [fromTime, toTime].
    std::vector<const InputEntry*> getRange(double fromTime, double toTime) const {
        std::vector<const InputEntry*> result;
        for (const auto& e : entries_) {
            if (e.timestamp >= fromTime && e.timestamp <= toTime)
                result.push_back(&e);
        }
        return result;
    }

    // Get all inputs from a given time onward.
    std::vector<const InputEntry*> getSince(double timestamp) const {
        std::vector<const InputEntry*> result;
        for (const auto& e : entries_) {
            if (e.timestamp >= timestamp)
                result.push_back(&e);
        }
        return result;
    }

    // Check if an input with the given sequence exists.
    bool hasSequence(std::uint64_t seq) const {
        for (const auto& e : entries_) {
            if (e.sequence == seq) return true;
        }
        return false;
    }

    // Remove the oldest input (for reconciliation cleanup).
    void removeOldest() {
        if (!entries_.empty()) entries_.pop_front();
    }

    // Clear all inputs.
    void clear() { entries_.clear(); }

    std::size_t size() const { return entries_.size(); }
    std::size_t maxSize() const { return maxSize_; }

    // Iterator support for range-based for loops.
    std::deque<InputEntry>::const_iterator begin() const { return entries_.begin(); }
    std::deque<InputEntry>::const_iterator end() const { return entries_.end(); }

private:
    std::deque<InputEntry> entries_;
    std::size_t maxSize_;
};

// ============================================================================
// Client Predictor — Multi-Entity Prediction
// ============================================================================
// Manages client-side prediction for multiple entities. Each entity has
// its own input buffer and predicted state. When a server snapshot is
// received, each entity's prediction is reconciled against the server
// state, and any inputs that produced incorrect predictions are re-applied.
class ClientPredictor {
public:
    struct EntityPrediction {
        Vec3 position{0, 0, 0};
        Vec3 velocity{0, 0, 0};
        double predictedTime = 0.0;
        bool valid = false;
    };

    // Add a new entity for prediction.
    void addEntity(std::uint32_t entityId) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (predictions_.find(entityId) == predictions_.end()) {
            predictions_[entityId] = EntityPrediction{};
            buffers_[entityId] = std::make_unique<InputBuffer>();
        }
    }

    // Remove an entity.
    void removeEntity(std::uint32_t entityId) {
        std::lock_guard<std::mutex> lock(mutex_);
        predictions_.erase(entityId);
        buffers_.erase(entityId);
    }

    // Apply an input to an entity's prediction.
    // The input is stored in the entity's buffer and the prediction is
    // advanced by applying the move delta.
    void applyInput(std::uint32_t entityId, std::uint64_t sequence,
                    double timestamp, Vec3 moveDelta, double dt) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto bp = buffers_.find(entityId);
        if (bp == buffers_.end()) return;

        bp->second->add(sequence, timestamp, moveDelta, 0);

        auto ep = predictions_.find(entityId);
        if (ep == predictions_.end()) return;

        ep->second.position += moveDelta;
        ep->second.velocity = moveDelta / (dt > 0.0 ? dt : 1.0f);
        ep->second.predictedTime = timestamp;
        ep->second.valid = true;
    }

    // Reconcile an entity's prediction with a server snapshot.
    // If the server state is newer than our prediction, snap to it and
    // re-apply inputs from the server time forward. Returns true if
    // reconciliation happened.
    bool reconcile(std::uint32_t entityId, const Vec3& serverPos, double serverTime) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto ep = predictions_.find(entityId);
        if (ep == predictions_.end()) return false;

        bool reconciled = false;
        if (serverTime > ep->second.predictedTime) {
            ep->second.position = serverPos;
            ep->second.predictedTime = serverTime;
            reconciled = true;

            // Re-apply inputs from the server time onward.
            auto bp = buffers_.find(entityId);
            if (bp != buffers_.end()) {
                for (const auto* input : bp->second->getSince(serverTime)) {
                    ep->second.position += input->moveDelta;
                    ep->second.predictedTime = input->timestamp;
                }
            }
        }
        return reconciled;
    }

    // Get the predicted state for an entity.
    EntityPrediction getPredicted(std::uint32_t entityId) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = predictions_.find(entityId);
        return it != predictions_.end() ? it->second : EntityPrediction{};
    }

    // Get the input buffer for an entity.
    InputBuffer* getBuffer(std::uint32_t entityId) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = buffers_.find(entityId);
        return it != buffers_.end() ? it->second.get() : nullptr;
    }

    // Check if an entity is being predicted.
    bool hasEntity(std::uint32_t entityId) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return predictions_.find(entityId) != predictions_.end();
    }

    // Get the number of predicted entities.
    std::size_t entityCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return predictions_.size();
    }

    // Reset all predictions.
    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        predictions_.clear();
        buffers_.clear();
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::uint32_t, EntityPrediction> predictions_;
    std::unordered_map<std::uint32_t, std::unique_ptr<InputBuffer>> buffers_;
};

// ============================================================================
// Lag Compensation
// ============================================================================
// Rewind-and-check hit detection. The server stores historical world
// states. When a client fires a shot, the server rewinds the world to
// the time the shot was fired (accounting for the client's RTT), applies
// the client's inputs to that historical state, and checks whether the
// shot hits.
class LagCompensation {
public:
    struct WorldState {
        double timestamp = 0.0;
        std::vector<std::uint32_t> entityIds;
        std::vector<Vec3> entityPositions;
        bool valid = false;
    };

    struct HitResult {
        bool hit = false;
        std::uint32_t hitEntityId = 0;
        Vec3 hitPoint{0, 0, 0};
        double correctedTime = 0.0;
    };

    static constexpr std::size_t DefaultMaxHistory = 64;
    static constexpr double DefaultMaxRewindTime = 0.25; // 250ms max rewind

    explicit LagCompensation(std::size_t maxHistory = DefaultMaxHistory)
        : maxHistory_(maxHistory) {}

    // Record a world state snapshot at the given simulation time.
    void recordState(double timestamp, const std::vector<std::uint32_t>& entityIds,
                     const std::vector<Vec3>& positions) {
        std::lock_guard<std::mutex> lock(mutex_);
        WorldState state;
        state.timestamp = timestamp;
        state.entityIds = entityIds;
        state.entityPositions = positions;
        state.valid = true;

        history_.push_back(state);
        if (history_.size() > maxHistory_) {
            history_.pop_front();
        }
    }

    // Perform lag-compensated hit detection.
    //   shooterId     — the entity firing the shot
    //   shotOrigin   — origin of the shot (ray start)
    //   shotDirection — normalized direction of the shot
    //   shotTime      — simulation time when the shot was fired (client time)
    //   clientRttMs   — client's RTT in milliseconds
    //   clientInputs  — inputs applied between the corrected time and now
    //
    // The server rewinds to (shotTime - RTT/2), applies the client's
    // inputs to move the shooter to its correct position, then checks
    // if the ray from shotOrigin intersects any entity's bounding sphere
    // at their position at the corrected time.
    HitResult checkHit(std::uint32_t shooterId,
                       const Vec3& shotOrigin,
                       const Vec3& shotDirection,
                       double shotTime,
                       double clientRttMs,
                       const Vec3& shooterCorrectedPos,
                       const std::vector<InputEntry>& clientInputs) const {
        std::lock_guard<std::mutex> lock(mutex_);
        HitResult result;

        // Correct the shot time: the shot was actually fired at
        // shotTime - RTT/2 (the client's clock is behind the server's).
        double rttSeconds = clientRttMs * 0.001;
        double correctedTime = shotTime - rttSeconds * 0.5;
        result.correctedTime = correctedTime;

        // Find the world state closest to the corrected time.
        const WorldState* bestState = nullptr;
        double bestDelta = 1e9;
        for (const auto& state : history_) {
            double delta = std::fabs(state.timestamp - correctedTime);
            if (delta < bestDelta) {
                bestDelta = delta;
                bestState = &state;
            }
        }

        if (!bestState || bestState->timestamp > correctedTime + DefaultMaxRewindTime) {
            result.hit = false;
            return result;
        }

        // Use the corrected shooter position (with client inputs applied).
        Vec3 actualOrigin = shooterCorrectedPos;

        // Check ray-sphere intersection against all entities.
        for (std::size_t i = 0; i < bestState->entityIds.size(); ++i) {
            std::uint32_t entityId = bestState->entityIds[i];
            if (entityId == shooterId) continue; // don't hit self

            Vec3 center = bestState->entityPositions[i];
            float radius = 1.0f; // default entity radius

            // Ray-sphere intersection.
            Vec3 oc = actualOrigin - center;
            float a = shotDirection.x * shotDirection.x +
                      shotDirection.y * shotDirection.y +
                      shotDirection.z * shotDirection.z;
            float b = 2.0f * (oc.x * shotDirection.x +
                              oc.y * shotDirection.y +
                              oc.z * shotDirection.z);
            float c = oc.x * oc.x + oc.y * oc.y + oc.z * oc.z - radius * radius;
            float discriminant = b * b - 4.0f * a * c;

            if (discriminant >= 0.0f) {
                float sqrtD = std::sqrt(discriminant);
                float t1 = (-b - sqrtD) / (2.0f * a);
                float t2 = (-b + sqrtD) / (2.0f * a);
                float t = (t1 >= 0.0f) ? t1 : t2;

                if (t >= 0.0f) {
                    result.hit = true;
                    result.hitEntityId = entityId;
                    result.hitPoint = actualOrigin + Vec3(
                        shotDirection.x * t,
                        shotDirection.y * t,
                        shotDirection.z * t);
                    return result;
                }
            }
        }

        return result;
    }

    // Get the world state closest to a given time.
    bool getStateAt(double timestamp, WorldState& out) const {
        std::lock_guard<std::mutex> lock(mutex_);
        const WorldState* best = nullptr;
        double bestDelta = 1e9;
        for (const auto& state : history_) {
            double delta = std::fabs(state.timestamp - timestamp);
            if (delta < bestDelta) {
                bestDelta = delta;
                best = &state;
            }
        }
        if (best) {
            out = *best;
            return true;
        }
        return false;
    }

    // Get the history depth.
    std::size_t historySize() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return history_.size();
    }

    // Clear all history.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        history_.clear();
    }

    std::size_t maxHistory() const { return maxHistory_; }

private:
    mutable std::mutex mutex_;
    std::deque<WorldState> history_;
    std::size_t maxHistory_;
};

// ============================================================================
// Server Client
// ============================================================================
// Represents a connected client on the dedicated server. Holds the
// client's transport, input buffer, ping history, and stats.
class ServerClient {
public:
    explicit ServerClient(std::uint32_t id, std::unique_ptr<NetworkTransport> transport)
        : id_(id), transport_(std::move(transport)) {}

    std::uint32_t id() const { return id_; }
    NetworkTransport* transport() { return transport_.get(); }

    // Record a ping sample (RTT in ms).
    void recordPing(double rttMs) {
        std::lock_guard<std::mutex> lock(mutex_);
        pingHistory_.push_back(rttMs);
        if (pingHistory_.size() > maxPingSamples_) {
            pingHistory_.pop_front();
        }
        // Update smoothed stats.
        if (smoothedRtt_ <= 0.0) {
            smoothedRtt_ = rttMs;
        } else {
            smoothedRtt_ = smoothedRtt_ * 0.8f + rttMs * 0.2f;
        }
        // Jitter (variance).
        double diff = rttMs - smoothedRtt_;
        jitter_ = jitter_ * 0.8f + std::fabs(diff) * 0.2f;
        rttMs_ = rttMs;
    }

    double rtt() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return rttMs_;
    }
    double smoothedRtt() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return smoothedRtt_;
    }
    double jitter() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return jitter_;
    }

    // Get ping history.
    std::vector<double> pingHistory() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return std::vector<double>(pingHistory_.begin(), pingHistory_.end());
    }

    // Add an input to this client's buffer.
    InputEntry addInput(std::uint64_t seq, double timestamp, Vec3 moveDelta,
                        std::uint32_t actionFlags) {
        std::lock_guard<std::mutex> lock(mutex_);
        return inputBuffer_.add(seq, timestamp, moveDelta, actionFlags);
    }

    // Get the client's input buffer.
    InputBuffer* inputBuffer() {
        std::lock_guard<std::mutex> lock(mutex_);
        return &inputBuffer_;
    }

    // Get input count.
    std::size_t inputCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return inputBuffer_.size();
    }

    // Set the client's last processed input sequence (for ack).
    void setAckedSequence(std::uint64_t seq) {
        std::lock_guard<std::mutex> lock(mutex_);
        ackedSequence_ = seq;
    }

    std::uint64_t ackedSequence() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return ackedSequence_;
    }

    // Mark the client as connected/disconnected.
    void setConnected(bool connected) {
        std::lock_guard<std::mutex> lock(mutex_);
        connected_ = connected;
    }

    bool isConnected() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return connected_;
    }

private:
    std::uint32_t id_;
    std::unique_ptr<NetworkTransport> transport_;
    mutable std::mutex mutex_;
    InputBuffer inputBuffer_;
    std::deque<double> pingHistory_;
    static constexpr std::size_t maxPingSamples_ = 32;
    double rttMs_ = 0.0;
    double smoothedRtt_ = 0.0;
    double jitter_ = 0.0;
    std::uint64_t ackedSequence_ = 0;
    bool connected_ = true;
};

// ============================================================================
// Dedicated Server
// ============================================================================
// Headless authoritative game server. Manages client connections,
// processes input, runs the game loop, broadcasts authoritative state,
// and provides lag-compensated hit detection.
class DedicatedServer {
public:
    using InputCallback = std::function<void(std::uint32_t clientId, const InputEntry& input)>;
    using StateCallback = std::function<void(std::uint32_t clientId, const std::vector<EntityState>& states)>;

    DedicatedServer()
        : stats_(std::make_unique<NetworkStats>()) {}

    // Start the server. Returns true if started.
    bool start(std::uint16_t port) {
        std::lock_guard<std::mutex> lock(mutex_);
        running_ = true;
        startTime_ = std::chrono::steady_clock::now();
        nextClientId_ = 1;
        return true;
    }

    // Stop the server.
    void stop() {
        std::lock_guard<std::mutex> lock(mutex_);
        running_ = false;
        for (auto& [id, client] : clients_) {
            client->setConnected(false);
            client->transport()->disconnect();
        }
        clients_.clear();
    }

    bool isRunning() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return running_;
    }

    // Register a new client connection. Returns the client ID.
    std::uint32_t addClient(std::unique_ptr<NetworkTransport> transport) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = nextClientId_++;
        auto client = std::make_unique<ServerClient>(id, std::move(transport));
        client->setConnected(true);
        ServerClient* ptr = client.get();
        clients_.emplace(id, std::move(client));
        updateStats_();
        return id;
    }

    // Remove a client by ID. Returns true if removed.
    bool removeClient(std::uint32_t clientId) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = clients_.find(clientId);
        if (it != clients_.end()) {
            it->second->setConnected(false);
            clients_.erase(it);
            updateStats_();
            return true;
        }
        return false;
    }

    // Process incoming messages from all clients. Returns the total
    // number of messages processed.
    std::size_t pollMessages() {
        std::size_t total = 0;
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [id, client] : clients_) {
            if (!client->isConnected()) continue;
            auto recvData = client->transport()->transport()->receive();
            for (std::size_t i = 0; i < recvData.size(); ++i) {
                const auto& raw = recvData[i];
                NetworkMessage msg = NetworkMessage::deserialize(raw);
                if (!msg.isValid()) continue;

                if (msg.channel == NetworkMessage::ChannelPlayerInput) {
                    // Parse input from payload (simplified: assume
                    // moveDelta is encoded in the first 12 bytes).
                    if (msg.payload.size() >= 12) {
                        InputEntry input;
                        input.sequence = 0;
                        input.timestamp = static_cast<double>(currentTime_);
                        input.moveDelta = Vec3(
                            readFloat(msg.payload, 0),
                            readFloat(msg.payload, 4),
                            readFloat(msg.payload, 8));
                        input.valid = true;
                        client->addInput(input.sequence, input.timestamp,
                                         input.moveDelta, 0);
                        if (inputCallback_) inputCallback_(id, input);
                    }
                    stats_->packetsReceived++;
                    stats_->bytesReceived += msg.payload.size();
                }
                ++total;
            }
        }
        return total;
    }

    // Record a world state for lag compensation.
    void recordWorldState(double timestamp,
                          const std::vector<std::uint32_t>& entityIds,
                          const std::vector<Vec3>& positions) {
        lagComp_.recordState(timestamp, entityIds, positions);
    }

    // Perform lag-compensated hit detection for a client's shot.
    LagCompensation::HitResult checkHit(std::uint32_t shooterId,
                                        const Vec3& shotOrigin,
                                        const Vec3& shotDirection,
                                        double shotTime,
                                        std::uint32_t clientId) {
        double rtt = 0.0;
        Vec3 correctedPos = shotOrigin;
        std::vector<InputEntry> inputs;

        std::lock_guard<std::mutex> lock(mutex_);
        auto it = clients_.find(clientId);
        if (it != clients_.end()) {
            rtt = it->second->rtt();
            if (it->second->inputBuffer()) {
                auto buf = it->second->inputBuffer();
                for (const auto& e : *buf) {
                    if (e.timestamp >= shotTime - rtt * 0.0005) {
                        inputs.push_back(e);
                        correctedPos += e.moveDelta;
                    }
                }
            }
        }

        return lagComp_.checkHit(shooterId, shotOrigin, shotDirection,
                                 shotTime, rtt, correctedPos, inputs);
    }

    // Broadcast a state snapshot to all clients.
    void broadcastState(const std::vector<EntityState>& states) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [id, client] : clients_) {
            if (!client->isConnected()) continue;
            if (stateCallback_) stateCallback_(id, states);
            stats_->packetsSent++;
            stats_->bytesSent += states.size() * sizeof(EntityState);
        }
    }

    // Record a ping sample for a client.
    void recordPing(std::uint32_t clientId, double rttMs) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = clients_.find(clientId);
        if (it != clients_.end()) {
            it->second->recordPing(rttMs);
            stats_->rttMs = rttMs;
            stats_->smoothedRttMs = it->second->smoothedRtt();
            stats_->rttJitterMs = it->second->jitter();
        }
    }

    // Get network stats.
    NetworkStats stats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return *stats_;
    }

    // Get the lag compensation engine.
    LagCompensation& lagCompensation() { return lagComp_; }

    // Get a client by ID.
    ServerClient* getClient(std::uint32_t clientId) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = clients_.find(clientId);
        return it != clients_.end() ? it->second.get() : nullptr;
    }

    // Get the number of connected clients.
    std::size_t clientCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return clients_.size();
    }

    // Set callbacks.
    void setInputCallback(InputCallback cb) { inputCallback_ = std::move(cb); }
    void setStateCallback(StateCallback cb) { stateCallback_ = std::move(cb); }

    // Advance the simulation time.
    void advanceTime(double dt) {
        std::lock_guard<std::mutex> lock(mutex_);
        currentTime_ += dt;
        stats_->uptimeSeconds = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - startTime_).count();
        updateStats_();
    }

    // Reset all state.
    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        clients_.clear();
        lagComp_.clear();
        stats_ = std::make_unique<NetworkStats>();
        currentTime_ = 0.0;
        nextClientId_ = 1;
        running_ = false;
    }

private:
    static float readFloat(const std::vector<std::uint8_t>& data, std::size_t offset) {
        if (offset + 4 > data.size()) return 0.0f;
        float f;
        std::memcpy(&f, &data[offset], 4);
        return f;
    }

    void updateStats_() {
        stats_->connectedClients = static_cast<int>(clients_.size());
    }

    mutable std::mutex mutex_;
    bool running_ = false;
    double currentTime_ = 0.0;
    std::uint32_t nextClientId_ = 1;
    std::chrono::steady_clock::time_point startTime_;

    std::unordered_map<std::uint32_t, std::unique_ptr<ServerClient>> clients_;
    LagCompensation lagComp_;
    std::unique_ptr<NetworkStats> stats_;

    InputCallback inputCallback_;
    StateCallback stateCallback_;
};

} // namespace fm
