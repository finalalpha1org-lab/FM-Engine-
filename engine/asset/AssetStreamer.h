// ============================================================================
// FM Engine — Async Asset Streamer (Step 18e, slice 1)
// ----------------------------------------------------------------------------
// Decouples asset loading from the render thread. Assets are requested
// by id, decoded off-thread via the JobSystem worker pool, and marked
// ready when complete. The render thread polls isReady() and binds the
// resource only once it has arrived.
//
// A real engine streams textures/meshes/shaders this way so a frame
// never stalls on a load. The loader callback runs on a worker thread,
// so it must be thread-safe and must not touch the RHI directly (the
// caller uploads the decoded payload to the GPU when ready).
//
// Priority: higher-priority requests are dequeued first. Ready assets
// are cached by id so repeated requests are instant.
// ============================================================================
#pragma once

#include "../core/JobSystem.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

enum class AssetState {
    Pending,    // requested, not yet dequeued
    Loading,    // dequeued, loader running on a worker
    Ready,      // loader finished successfully
    Failed,     // loader threw or returned invalid
};

// A request for a single asset. The loader decodes the asset bytes and
// returns them (e.g. raw pixel data, mesh vertices); the caller uploads
// them to the GPU once Ready.
struct AssetRequest {
    std::string id;
    int priority = 0;  // higher = dequeued first
    AssetState state = AssetState::Pending;
    std::string error;  // set on Failed
    std::vector<std::uint8_t> payload;  // decoded bytes (on Ready)

    // Decodes the asset. Runs on a worker thread. Returns the payload
    // (empty on failure). Captured by the job; must be thread-safe.
    std::function<std::vector<std::uint8_t>()> loader;
};

// Async asset loading queue backed by the JobSystem.
class AssetStreamer {
public:
    explicit AssetStreamer(JobSystem& jobs) : jobs_(jobs) {}

    // Requests an asset. If already Ready, returns immediately.
    // If already Pending/Loading, the request is a no-op (dedup).
    // If Failed, the request is retried.
    void request(const std::string& id, int priority,
                 std::function<std::vector<std::uint8_t>()> loader) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = assets_.find(id);
        if (it != assets_.end()) {
            // Ready or already in flight → nothing to do. A Failed
            // request falls through and is retried (replaced).
            if (it->second.state == AssetState::Ready ||
                it->second.state == AssetState::Loading ||
                it->second.state == AssetState::Pending)
                return;
        }
        AssetRequest req;
        req.id = id;
        req.priority = priority;
        req.state = AssetState::Pending;
        req.loader = std::move(loader);
        assets_[id] = std::move(req);
        pending_.push_back(id);
    }

    // Dequeues pending requests (highest priority first) and starts
    // their loaders on worker threads. Call once per frame (or before
    // consuming results) to keep the pipeline fed.
    void dispatch() {
        std::vector<std::string> toStart;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            // Sort pending by priority descending (stable).
            std::stable_sort(pending_.begin(), pending_.end(),
                             [this](const std::string& a,
                                    const std::string& b) {
                                 return assets_[a].priority >
                                        assets_[b].priority;
                             });
            toStart.swap(pending_);
            for (const std::string& id : toStart) {
                auto it = assets_.find(id);
                if (it == assets_.end()) continue;
                it->second.state = AssetState::Loading;
            }
        }
        for (const std::string& id : toStart) {
            // Snapshot the loader under the lock, then release before
            // the worker runs it.
            std::function<std::vector<std::uint8_t>()> loader;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = assets_.find(id);
                if (it == assets_.end()) continue;
                loader = it->second.loader;
            }
            std::string idCopy = id;
            jobs_.submit([this, idCopy, loader]() {
                std::vector<std::uint8_t> payload;
                std::string error;
                try {
                    payload = loader();
                    if (payload.empty())
                        error = "loader returned empty payload";
                } catch (const std::exception& e) {
                    error = std::string("loader threw: ") + e.what();
                } catch (...) {
                    error = "loader threw unknown exception";
                }
                std::lock_guard<std::mutex> lock(mutex_);
                auto it = assets_.find(idCopy);
                if (it == assets_.end()) return;
                if (error.empty()) {
                    it->second.payload = std::move(payload);
                    it->second.state = AssetState::Ready;
                } else {
                    it->second.error = error;
                    it->second.state = AssetState::Failed;
                }
                // Wake any waiter blocked in waitReady. Notified under
                // the lock so a waiter between predicate-check and wait
                // cannot miss the signal.
                cv_.notify_all();
            });
        }
    }

    // True if the asset has finished loading successfully.
    bool isReady(const std::string& id) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = assets_.find(id);
        return it != assets_.end() && it->second.state == AssetState::Ready;
    }

    // Returns the decoded payload for a ready asset (empty if not ready).
    std::vector<std::uint8_t> payload(const std::string& id) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = assets_.find(id);
        if (it == assets_.end() || it->second.state != AssetState::Ready)
            return {};
        return it->second.payload;
    }

    AssetState state(const std::string& id) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = assets_.find(id);
        return it != assets_.end() ? it->second.state : AssetState::Failed;
    }

    // Waits (blocks the calling thread) for a specific asset to finish.
    // Returns true if it became Ready, false on timeout/failure/unknown.
    // Uses a condition variable (not busy-polling) so the caller sleeps
    // until the worker signals completion.
    bool waitReady(const std::string& id) {
        std::unique_lock<std::mutex> lock(mutex_);
        // Wait until the asset reaches a terminal state (Ready/Failed)
        // or the timeout elapses. The predicate is re-checked on every
        // notify and on timeout, so a state set before we wait is caught.
        cv_.wait_for(lock, std::chrono::seconds(1), [this, &id] {
            auto it = assets_.find(id);
            return it == assets_.end() ||
                   it->second.state == AssetState::Ready ||
                   it->second.state == AssetState::Failed;
        });
        auto it = assets_.find(id);
        if (it == assets_.end()) return false;
        return it->second.state == AssetState::Ready;
    }

    // Waits for all in-flight loads to complete.
    void waitAll() { jobs_.waitAll(); }

    std::size_t pendingCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return pending_.size();
    }
    std::size_t readyCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::size_t n = 0;
        for (const auto& [id, req] : assets_)
            if (req.state == AssetState::Ready) ++n;
        return n;
    }

private:
    JobSystem& jobs_;
    mutable std::mutex mutex_;
    mutable std::condition_variable cv_;
    std::unordered_map<std::string, AssetRequest> assets_;
    std::vector<std::string> pending_;
};

} // namespace fm
