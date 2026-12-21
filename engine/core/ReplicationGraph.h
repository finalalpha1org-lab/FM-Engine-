// ============================================================================
// FM Engine — Replication Graph (Step 31nn)
// ----------------------------------------------------------------------------
// Optimized network replication for large worlds. Builds on the existing
// NetworkReplication.h (entity snapshots, delta compression) by adding
// entity clustering, replication groups, prediction/interpolation, and
// optimized update scheduling to reduce redundant network updates.
//
//   * ReplicationCluster — groups entities by spatial proximity so only
//     clusters near each client are replicated (Unreal-style)
//   * ReplicationGroup  — a named group of entities with shared update
//     frequency and priority (e.g., "players", "enemies", "props")
//   * EntityPrediction  — client-side prediction of entity state with
//     reconciliation against server snapshots
//   * InterpolationBuffer — time-based interpolation of entity transforms
//     between received snapshots for smooth rendering
//   * ReplicationGraph  — the manager: builds clusters, schedules updates,
//     filters by client interest, and drives prediction/interpolation
//
// Ported from Unreal Engine Replication Graph, Unity Netcode, Mirror
// Networking (MIT licensed open-source patterns).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <core/NetworkReplication.h>
#include <rendering/Frustum.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {

// ============================================================================
// Replication Group
// ============================================================================
// A named group of entities with shared replication properties.
struct ReplicationGroup {
    std::string name;
    float updateFrequency = 1.0f;     // seconds between updates
    int  priority = 0;                // higher = sent first
    bool predictable = false;         // supports client prediction
    bool interpolate = false;         // supports render interpolation

    ReplicationGroup() = default;
    explicit ReplicationGroup(std::string n) : name(std::move(n)) {}
    ReplicationGroup(std::string n, float freq, int pri)
        : name(std::move(n)), updateFrequency(freq), priority(pri) {}
};

// ============================================================================
// Entity State (predicted/interpolated)
// ============================================================================
struct EntityState {
    std::uint32_t networkId = 0;
    Vec3 position{0, 0, 0};
    Vec3 velocity{0, 0, 0};
    float timestamp = 0.0f;           // server time of this state
    bool  valid = false;
};

// ============================================================================
// Interpolation Buffer
// ============================================================================
// Time-based interpolation of entity transforms between snapshots.
class InterpolationBuffer {
public:
    // Add a received state. Returns the number of states buffered.
    std::size_t push(const EntityState& state) {
        states_.push_back(state);
        // Limit buffer size.
        if (states_.size() > maxBufferSize_)
            states_.erase(states_.begin());
        return states_.size();
    }

    // Get the interpolated state at time `t`. If no state is available,
    // returns the latest state.
    EntityState interpolate(float t) const {
        if (states_.empty()) return EntityState();
        if (states_.size() == 1) return states_[0];

        // Find the two states surrounding time t.
        // If t is before all states, return the first.
        if (t <= states_.front().timestamp) return states_.front();
        // If t is after all states, return the latest.
        if (t >= states_.back().timestamp) return states_.back();

        for (std::size_t i = 1; i < states_.size(); ++i) {
            if (t <= states_[i].timestamp) {
                const EntityState& prev = states_[i - 1];
                const EntityState& next = states_[i];
                float dt = next.timestamp - prev.timestamp;
                if (dt < 1e-6f) return next;
                float alpha = (t - prev.timestamp) / dt;
                EntityState result;
                result.networkId = next.networkId;
                result.position = prev.position + (next.position - prev.position) * alpha;
                result.velocity = prev.velocity + (next.velocity - prev.velocity) * alpha;
                result.timestamp = t;
                result.valid = true;
                return result;
            }
        }
        return states_.back();
    }

    // Get the latest state.
    const EntityState& latest() const {
        return states_.empty() ? emptyState_ : states_.back();
    }

    void clear() { states_.clear(); }
    std::size_t size() const { return states_.size(); }

    void setMaxBufferSize(std::size_t n) { maxBufferSize_ = n; }

private:
    std::vector<EntityState> states_;
    std::size_t maxBufferSize_ = 32;
    EntityState emptyState_;
};

// ============================================================================
// Prediction
// ============================================================================
// Client-side prediction of entity state with reconciliation.
class EntityPrediction {
public:
    // Apply a client input (movement) to the predicted state.
    void applyInput(const Vec3& moveDelta, float dt) {
        predicted_.velocity = moveDelta / dt;
        predicted_.position += moveDelta;
        predicted_.timestamp += dt;
        predicted_.valid = true;
    }

    // Reconcile against a server snapshot. If the server state is newer
    // than the prediction, snap to the server state. Returns true if
    // reconciliation occurred.
    bool reconcile(const EntityState& serverState) {
        if (!serverState.valid) return false;
        if (predicted_.valid && serverState.timestamp <= predicted_.timestamp)
            return false;
        // Snap to server state (prediction was wrong).
        predicted_ = serverState;
        reconciled_ = true;
        return true;
    }

    const EntityState& predicted() const { return predicted_; }
    bool wasReconciled() const { return reconciled_; }
    void clearReconciled() { reconciled_ = false; }
    void reset() {
        predicted_ = EntityState();
        reconciled_ = false;
    }

private:
    EntityState predicted_;
    bool reconciled_ = false;
};

// ============================================================================
// Replication Cluster
// ============================================================================
// A spatial cluster of entities. Only clusters near a client's interest
// region are replicated to that client.
struct ReplicationCluster {
    std::uint32_t id = 0;
    std::string name;
    AABB bounds;                      // world-space AABB of all entities
    std::vector<std::uint32_t> entityIds;  // network IDs of entities in this cluster
    float lastUpdateTime = 0.0f;
    bool dirty = false;

    ReplicationCluster() = default;
    ReplicationCluster(std::uint32_t id, const std::string& name, const AABB& b)
        : id(id), name(name), bounds(b) {}

    bool contains(const AABB& other) const {
        return bounds.min.x <= other.max.x && bounds.max.x >= other.min.x &&
               bounds.min.y <= other.max.y && bounds.max.y >= other.min.y &&
               bounds.min.z <= other.max.z && bounds.max.z >= other.min.z;
    }

    // Distance from a point to the cluster bounds (0 if inside).
    float distanceTo(const Vec3& point) const {
        Vec3 mn = bounds.min, mx = bounds.max;
        Vec3 c(std::clamp(point.x, mn.x, mx.x),
               std::clamp(point.y, mn.y, mx.y),
               std::clamp(point.z, mn.z, mx.z));
        return (point - c).length();
    }

    std::size_t entityCount() const { return entityIds.size(); }
};

// ============================================================================
// Client Interest
// ============================================================================
// Tracks which clusters a client is interested in, based on proximity.
struct ClientInterest {
    std::uint32_t clientId = 0;
    Vec3 position{0, 0, 0};
    float radius = 100.0f;             // interest radius
    std::unordered_set<std::uint32_t> interestedClusters;

    // Check if a cluster is within the client's interest radius.
    bool isInterested(const ReplicationCluster& cluster) const {
        return cluster.distanceTo(position) <= radius;
    }

    void update(const std::vector<ReplicationCluster>& clusters) {
        interestedClusters.clear();
        for (const auto& c : clusters) {
            if (isInterested(c))
                interestedClusters.insert(c.id);
        }
    }
};

// ============================================================================
// Replication Graph
// ============================================================================
// The manager: builds clusters, manages groups, schedules updates,
// filters by client interest, and drives prediction/interpolation.
class ReplicationGraph {
public:
    ReplicationGraph() = default;

    // ---- Groups ----
    void addGroup(const ReplicationGroup& group) {
        std::lock_guard<std::mutex> lock(mutex_);
        groups_[group.name] = group;
    }

    ReplicationGroup* getGroup(const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = groups_.find(name);
        return it != groups_.end() ? &it->second : nullptr;
    }

    std::size_t groupCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return groups_.size();
    }

    // ---- Clusters ----
    // Add an entity to a cluster by network ID.
    std::uint32_t addCluster(const std::string& name, const AABB& bounds) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = nextClusterId_++;
        clusters_.emplace(id, ReplicationCluster(id, name, bounds));
        return id;
    }

    // Add an entity to a cluster.
    void addEntityToCluster(std::uint32_t clusterId, std::uint32_t networkId) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = clusters_.find(clusterId);
        if (it == clusters_.end()) return;
        if (std::find(it->second.entityIds.begin(), it->second.entityIds.end(),
                      networkId) == it->second.entityIds.end()) {
            it->second.entityIds.push_back(networkId);
            it->second.dirty = true;
        }
    }

    // Remove an entity from all clusters.
    void removeEntity(std::uint32_t networkId) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [id, cluster] : clusters_) {
            auto it = std::find(cluster.entityIds.begin(), cluster.entityIds.end(), networkId);
            if (it != cluster.entityIds.end()) {
                cluster.entityIds.erase(it);
                cluster.dirty = true;
            }
        }
    }

    ReplicationCluster* getCluster(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = clusters_.find(id);
        return it != clusters_.end() ? &it->second : nullptr;
    }

    std::size_t clusterCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return clusters_.size();
    }

    std::vector<ReplicationCluster> allClusters() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<ReplicationCluster> result;
        result.reserve(clusters_.size());
        for (const auto& [id, c] : clusters_) result.push_back(c);
        return result;
    }

    // ---- Clients ----
    void addClient(std::uint32_t clientId, const Vec3& position, float radius) {
        std::lock_guard<std::mutex> lock(mutex_);
        ClientInterest ci;
        ci.clientId = clientId;
        ci.position = position;
        ci.radius = radius;
        clients_[clientId] = std::move(ci);
    }

    void updateClientPosition(std::uint32_t clientId, const Vec3& position) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = clients_.find(clientId);
        if (it != clients_.end()) {
            it->second.position = position;
            it->second.update(allClustersUnsafe());
        }
    }

    ClientInterest* getClient(std::uint32_t clientId) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = clients_.find(clientId);
        return it != clients_.end() ? &it->second : nullptr;
    }

    std::size_t clientCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return clients_.size();
    }

    // ---- Update scheduling ----
    // Step the replication graph forward by dt. Marks clusters as dirty
    // if their update frequency has elapsed. Returns the number of
    // clusters that need to be sent this frame.
    std::size_t step(float dt, float currentTime) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t dirtyCount = 0;
        for (auto& [id, cluster] : clusters_) {
            cluster.lastUpdateTime += dt;
            // Check if any group's frequency has elapsed.
            for (const auto& [gname, group] : groups_) {
                if (cluster.entityIds.empty()) continue;
                if (cluster.lastUpdateTime >= group.updateFrequency) {
                    cluster.dirty = true;
                    cluster.lastUpdateTime = 0.0f;
                    ++dirtyCount;
                    break;
                }
            }
            // Update client interests.
            for (auto& [cid, client] : clients_) {
                if (client.isInterested(cluster))
                    client.interestedClusters.insert(id);
                else
                    client.interestedClusters.erase(id);
            }
        }
        return dirtyCount;
    }

    // Get the clusters that should be sent to a client (interested + dirty).
    std::vector<ReplicationCluster> getClustersForClient(std::uint32_t clientId) const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<ReplicationCluster> result;
        auto cit = clients_.find(clientId);
        if (cit == clients_.end()) return result;

        for (const auto& [id, cluster] : clusters_) {
            if (cit->second.interestedClusters.count(id) && cluster.dirty)
                result.push_back(cluster);
        }
        return result;
    }

    // ---- Prediction / Interpolation ----
    // Get or create a prediction for an entity.
    EntityPrediction& getPrediction(std::uint32_t networkId) {
        std::lock_guard<std::mutex> lock(mutex_);
        return predictions_[networkId];
    }

    // Get or create an interpolation buffer for an entity.
    InterpolationBuffer& getInterpolation(std::uint32_t networkId) {
        std::lock_guard<std::mutex> lock(mutex_);
        return interpolations_[networkId];
    }

    // Reconcile an entity's prediction against a server state.
    bool reconcileEntity(std::uint32_t networkId, const EntityState& state) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = predictions_.find(networkId);
        if (it == predictions_.end()) return false;
        return it->second.reconcile(state);
    }

    // Push a server state to interpolation and reconcile prediction.
    void receiveState(std::uint32_t networkId, const EntityState& state) {
        std::lock_guard<std::mutex> lock(mutex_);
        interpolations_[networkId].push(state);
        auto it = predictions_.find(networkId);
        if (it != predictions_.end())
            it->second.reconcile(state);
    }

    // Get the interpolated render state for an entity.
    EntityState getRenderState(std::uint32_t networkId, float renderTime) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = interpolations_.find(networkId);
        if (it != interpolations_.end())
            return it->second.interpolate(renderTime);
        // Fall back to prediction.
        auto pit = predictions_.find(networkId);
        if (pit != predictions_.end())
            return pit->second.predicted();
        return EntityState();
    }

    // ---- Stats ----
    std::string stats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::ostringstream os;
        os << "=== Replication Graph Stats ===\n";
        os << "Groups:     " << groups_.size() << "\n";
        os << "Clusters:   " << clusters_.size() << "\n";
        os << "Clients:    " << clients_.size() << "\n";
        os << "Predictions: " << predictions_.size() << "\n";
        os << "Interpolations: " << interpolations_.size() << "\n";
        std::size_t totalEntities = 0;
        for (const auto& [id, c] : clusters_)
            totalEntities += c.entityCount();
        os << "Entities:   " << totalEntities << "\n";
        std::size_t dirtyClusters = 0;
        for (const auto& [id, c] : clusters_)
            if (c.dirty) ++dirtyClusters;
        os << "Dirty:      " << dirtyClusters << "\n";
        os << "============================\n";
        return os.str();
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        groups_.clear();
        clusters_.clear();
        clients_.clear();
        predictions_.clear();
        interpolations_.clear();
        nextClusterId_ = 1;
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::string, ReplicationGroup> groups_;
    std::unordered_map<std::uint32_t, ReplicationCluster> clusters_;
    std::unordered_map<std::uint32_t, ClientInterest> clients_;
    std::unordered_map<std::uint32_t, EntityPrediction> predictions_;
    std::unordered_map<std::uint32_t, InterpolationBuffer> interpolations_;
    std::uint32_t nextClusterId_ = 1;

    std::vector<ReplicationCluster> allClustersUnsafe() const {
        std::vector<ReplicationCluster> result;
        result.reserve(clusters_.size());
        for (const auto& [id, c] : clusters_) result.push_back(c);
        return result;
    }
};

} // namespace fm
