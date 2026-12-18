// ============================================================================
// FM Engine — World Chunk Streamer (Step 18e, slice 2)
// ----------------------------------------------------------------------------
// Streams a world in chunks (fixed-size regions) based on camera
// proximity: chunks near the camera are loaded, distant ones unloaded.
// This is the "world streaming" half of asset streaming — it decides
// WHICH chunks to keep resident and routes their loading through the
// AssetStreamer (off-thread decode).
//
// Each chunk has a world-space AABB and a load state. On update(), the
// streamer computes every chunk's distance to the camera, assigns a
// priority, and issues load requests for high-priority unloaded chunks
// while unloading chunks that fall below the unload radius.
//
// Loaded chunks expose their payload (via the AssetStreamer) for the
// renderer to draw. Visibility can be fed by the Culler (18d): only
// loaded + frustum-visible chunks are drawn.
// ============================================================================
#pragma once

#include "AssetStreamer.h"
#include "../rendering/Frustum.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

enum class ChunkState {
    Unloaded,  // not resident
    Loading,   // requested, payload in flight
    Loaded,    // payload ready
};

// A world chunk: a fixed region identified by integer chunk coordinates.
struct WorldChunk {
    // Integer chunk coordinates (e.g. (3, -2, 1)).
    std::int32_t cx = 0, cy = 0, cz = 0;
    // World-space AABB covering the chunk.
    AABB bounds;
    ChunkState state = ChunkState::Unloaded;

    std::string id() const {
        return std::to_string(cx) + ":" + std::to_string(cy) + ":" +
               std::to_string(cz);
    }

    // World-space position of the chunk center.
    Vec3 center() const { return bounds.center(); }
};

// Streams a world of chunks around a moving camera.
class WorldStreamer {
public:
    explicit WorldStreamer(AssetStreamer& streamer) : streamer_(streamer) {}

    // Adds a chunk definition (position + size). The chunk is
    // initially Unloaded.
    void addChunk(std::int32_t cx, std::int32_t cy, std::int32_t cz,
                  const AABB& bounds) {
        WorldChunk c;
        c.cx = cx; c.cy = cy; c.cz = cz;
        c.bounds = bounds;
        c.state = ChunkState::Unloaded;
        chunks_[c.id()] = c;
    }

    // Per-chunk loader: given a chunk id, returns its payload. Runs
    // off-thread via the AssetStreamer.
    void setLoader(std::function<std::vector<std::uint8_t>(
                      const std::string& chunkId)> loader) {
        loader_ = std::move(loader);
    }

    // Streams chunks around the camera. Loads chunks within
    // `loadRadius` (by priority = closeness) and unloads chunks
    // beyond `unloadRadius`. Returns the list of chunk ids that are
    // Loaded and currently resident.
    std::vector<std::string> update(const Vec3& cameraPos,
                                    float loadRadius,
                                    float unloadRadius) {
        // ---- Unload chunks beyond the unload radius.
        for (auto& [id, chunk] : chunks_) {
            if (chunk.state != ChunkState::Loaded)
                continue;
            float d = (chunk.center() - cameraPos).length();
            if (d > unloadRadius) {
                chunk.state = ChunkState::Unloaded;
            }
        }

        // ---- Load chunks within the load radius, by priority.
        // Collect candidates, sort by distance (closest first), and
        // request loads for unloaded ones up to a cap.
        std::vector<std::pair<float, std::string>> candidates;
        for (auto& [id, chunk] : chunks_) {
            if (chunk.state == ChunkState::Loaded)
                continue;
            float d = (chunk.center() - cameraPos).length();
            if (d <= loadRadius) {
                // Priority: closer = higher. Invert distance so the
                // streamer dequeues nearest first.
                candidates.emplace_back(d, id);
            }
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const auto& a, const auto& b) {
                      return a.first < b.first;
                  });

        for (const auto& [dist, id] : candidates) {
            auto& chunk = chunks_[id];
            if (chunk.state != ChunkState::Unloaded)
                continue;
            // Priority: 1000 - distance so nearest loads first.
            int priority = static_cast<int>(1000.0f - dist);
            std::string idCopy = id;
            streamer_.request(idCopy, priority, [this, idCopy]() {
                return loader_ ? loader_(idCopy)
                               : std::vector<std::uint8_t>{};
            });
            chunk.state = ChunkState::Loading;
        }

        // ---- Dispatch loads and reconcile states.
        streamer_.dispatch();
        for (auto& [id, chunk] : chunks_) {
            if (chunk.state == ChunkState::Loading) {
                // Block until the chunk's load job finishes, then reconcile.
                streamer_.waitReady(id);
                if (streamer_.isReady(id))
                    chunk.state = ChunkState::Loaded;
                else if (streamer_.state(id) == AssetState::Failed)
                    chunk.state = ChunkState::Unloaded;
            }
        }

        // ---- Collect resident loaded chunks.
        std::vector<std::string> resident;
        for (const auto& [id, chunk] : chunks_) {
            if (chunk.state == ChunkState::Loaded)
                resident.push_back(id);
        }
        return resident;
    }

    // Returns the payload of a loaded chunk (empty if not loaded).
    std::vector<std::uint8_t> chunkPayload(const std::string& id) const {
        return streamer_.payload(id);
    }

    ChunkState chunkState(const std::string& id) const {
        auto it = chunks_.find(id);
        return it != chunks_.end() ? it->second.state
                                   : ChunkState::Unloaded;
    }

    std::size_t chunkCount() const { return chunks_.size(); }
    std::size_t loadedCount() const {
        std::size_t n = 0;
        for (const auto& [id, c] : chunks_)
            if (c.state == ChunkState::Loaded) ++n;
        return n;
    }

private:
    AssetStreamer& streamer_;
    std::function<std::vector<std::uint8_t>(const std::string&)> loader_;
    std::unordered_map<std::string, WorldChunk> chunks_;
};

} // namespace fm
