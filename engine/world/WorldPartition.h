// ============================================================================
// FM Engine — World: World Partition + Data Layers System (Step 31gg)
// ----------------------------------------------------------------------------
// A Unreal-style World Partition system with Data Layers for
// large-world streaming. Composes the existing SceneChunk and
// WorldStreamer infrastructure with a data-layer-aware relevance
// engine.
//
//   World Partition divides the world into a global grid of cells.
//   Each cell tracks streaming state per data layer. Relevance is
//   calculated based on camera proximity, streaming volumes, and
//   active data layers — only relevant cells with active layers are
//   streamed in.
//
//   Data Layers are logical groupings of world content (Gameplay,
//   Environment, UI, etc.) with independent activation states.
//   Cells stream in/out based on which data layers are active and
//   relevant.
//
//   Inspired by open-source patterns: Unreal World Partition +
//   Data Layers, Unity Addressables, Godot SceneTree (MIT/similar).
//
// License: MIT (ported from Unreal / Unity / Godot patterns) / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <rendering/Frustum.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fm {

// ============================================================================
// Data Layer
// ============================================================================

// The streaming state of a data layer within a cell.
enum class DataLayerState {
    Inactive,    // layer is disabled — content never streams in
    NotLoaded,   // layer is active but content not yet streamed
    Loading,     // content streaming in
    Loaded,      // content resident in memory
    Visible,     // content loaded and relevant (drawn/active)
    Unloading    // content being streamed out
};

// Returns a human-readable string for the data layer state.
inline const char* dataLayerStateName(DataLayerState s) {
    switch (s) {
        case DataLayerState::Inactive:    return "Inactive";
        case DataLayerState::NotLoaded:   return "NotLoaded";
        case DataLayerState::Loading:     return "Loading";
        case DataLayerState::Loaded:      return "Loaded";
        case DataLayerState::Visible:     return "Visible";
        case DataLayerState::Unloading:   return "Unloading";
    }
    return "Unknown";
}

// A data layer: a named logical grouping of world content.
// Data layers control which content streams in and when. Each layer
// has a state (Inactive/NotLoaded/Loaded/Visible) and a priority.
struct DataLayer {
    std::string name;          // unique name (e.g., "Gameplay", "Environment")
    std::string description;   // human-readable description
    DataLayerState state = DataLayerState::NotLoaded;
    bool isDynamic = false;    // dynamic layers can change at runtime
    float priority = 0.0f;     // load priority (higher = stream first)
    bool isAlwaysLoaded = false; // always loaded regardless of relevance

    DataLayer() = default;
    DataLayer(std::string n, std::string desc = "")
        : name(std::move(n)), description(std::move(desc)) {}
};

// ============================================================================
// Streaming Volume
// ============================================================================

// A streaming volume defines a region where streaming is active for
// a specific data layer. Cells within a volume are streamed in;
// cells outside all volumes for a layer are not.
struct StreamingVolume {
    AABB bounds;
    std::string dataLayer;   // which data layer this volume affects
    float priority = 0.0f;   // volume priority (higher = stream first)
    bool enabled = true;

    StreamingVolume() = default;
    StreamingVolume(AABB b, std::string layer)
        : bounds(std::move(b)), dataLayer(std::move(layer)) {}

    bool contains(const Vec3& pos) const {
        return pos.x >= bounds.min.x && pos.x <= bounds.max.x &&
               pos.y >= bounds.min.y && pos.y <= bounds.max.y &&
               pos.z >= bounds.min.z && pos.z <= bounds.max.z;
    }
};

// ============================================================================
// World Partition Cell
// ============================================================================

// A cell in the world partition grid. Each cell tracks streaming
// state per data layer, plus relevance calculation results.
struct WorldPartitionCell {
    std::int32_t cx = 0, cy = 0, cz = 0;  // grid coordinates
    Vec3 worldPosition;                     // world-space center
    AABB bounds;                           // world-space AABB

    // Per-data-layer streaming state.
    std::unordered_map<std::string, DataLayerState> layerStates;

    // Whether the cell has content assigned for any layer.
    bool hasContent = false;

    // Streaming progress [0, 1] for the current loading layer.
    float streamProgress = 0.0f;

    // Relevance calculation results (updated by calculateRelevance).
    float relevance = 0.0f;       // 0..1 relevance score
    bool isRelevant = false;      // is the cell relevant at all
    bool isInStreamingVolume = false; // is any active volume covering this cell

    WorldPartitionCell() = default;
    WorldPartitionCell(std::int32_t x, std::int32_t y, std::int32_t z)
        : cx(x), cy(y), cz(z) {}

    // Returns a unique cell ID string.
    std::string id() const {
        return std::to_string(cx) + ":" + std::to_string(cy) + ":" +
               std::to_string(cz);
    }

    // Returns the state of a specific data layer in this cell.
    DataLayerState getLayerState(const std::string& layer) const {
        auto it = layerStates.find(layer);
        return it != layerStates.end() ? it->second : DataLayerState::Inactive;
    }

    // Sets the state of a specific data layer in this cell.
    void setLayerState(const std::string& layer, DataLayerState state) {
        layerStates[layer] = state;
    }

    // Returns true if the cell is loaded for a given layer.
    bool isLoaded(const std::string& layer) const {
        auto state = getLayerState(layer);
        return state == DataLayerState::Loaded ||
               state == DataLayerState::Visible;
    }

    // Returns true if the cell is visible for a given layer.
    bool isVisible(const std::string& layer) const {
        return getLayerState(layer) == DataLayerState::Visible;
    }

    // Returns the list of layers that are loaded or visible.
    std::vector<std::string> activeLayers() const {
        std::vector<std::string> result;
        for (const auto& [name, state] : layerStates) {
            if (state == DataLayerState::Loaded ||
                state == DataLayerState::Visible) {
                result.push_back(name);
            }
        }
        return result;
    }
};

// ============================================================================
// Streaming Request
// ============================================================================

// A streaming request: load or unload a cell for a specific layer.
struct StreamingRequest {
    std::int32_t cx = 0, cy = 0, cz = 0;
    std::string dataLayer;
    bool isLoad = true;       // true = load, false = unload
    float priority = 0.0f;    // request priority
    std::uint64_t id = 0;     // unique request ID

    StreamingRequest() = default;
    StreamingRequest(std::int32_t x, std::int32_t y, std::int32_t z,
                     std::string layer, bool load, float prio = 0.0f)
        : cx(x), cy(y), cz(z),
          dataLayer(std::move(layer)),
          isLoad(load), priority(prio) {}
};

// ============================================================================
// World Partition
// ============================================================================

// The World Partition system: divides the world into a global grid
// of cells, manages data layers, calculates relevance based on
// camera position and streaming volumes, and manages streaming
// requests for cell load/unload.
//
//   - setGridOrigin / setCellSize: configure the partition grid
//   - addDataLayer: register a data layer
//   - addStreamingVolume: define where streaming is active
//   - setCellContent: assign content to a cell for a layer
//   - calculateRelevance: compute which cells are relevant
//   - update: process streaming requests, transition cell states
//   - getRelevantLoadedCells: query cells that are loaded and relevant
//
// Thread-safe via mutex. No existing engine systems are modified.
class WorldPartition {
public:
    static WorldPartition& instance() {
        static WorldPartition wp;
        return wp;
    }

    // ---- Grid configuration ----

    // Sets the world-space origin of the partition grid.
    void setGridOrigin(Vec3 origin) {
        gridOrigin_ = origin;
    }

    // Returns the world-space origin of the partition grid.
    Vec3 gridOrigin() const { return gridOrigin_; }

    // Sets the size of each cell (in world units).
    void setCellSize(float size) {
        if (size > 0.0f) cellSize_ = size;
    }

    // Returns the size of each cell (in world units).
    float cellSize() const { return cellSize_; }

    // Enables or disables the partition.
    void setEnabled(bool on) { enabled_ = on; }

    // Returns true if the partition is enabled.
    bool isEnabled() const { return enabled_; }

    // ---- Data layers ----

    // Adds a data layer. Replaces any existing layer with the same name.
    void addDataLayer(const DataLayer& layer);

    // Adds a data layer by name (with default settings).
    void addDataLayer(const std::string& name, const std::string& desc = "");

    // Returns a data layer by name, or nullptr if not found.
    DataLayer* getDataLayer(const std::string& name);

    // Returns a data layer by name (const), or nullptr if not found.
    const DataLayer* getDataLayer(const std::string& name) const;

    // Returns true if a data layer exists.
    bool hasDataLayer(const std::string& name) const;

    // Returns all data layer names (sorted).
    std::vector<std::string> dataLayerNames() const;

    // Returns the number of data layers.
    std::size_t dataLayerCount() const;

    // Removes a data layer. Returns true if removed.
    bool removeDataLayer(const std::string& name);

    // Sets the state of a data layer. Returns true if the layer exists.
    bool setDataLayerState(const std::string& name, DataLayerState state);

    // Returns the state of a data layer.
    DataLayerState getDataLayerState(const std::string& name) const;

    // Sets whether a data layer is dynamic.
    bool setDataLayerDynamic(const std::string& name, bool dynamic);

    // Sets the priority of a data layer.
    bool setDataLayerPriority(const std::string& name, float priority);

    // ---- Streaming volumes ----

    // Adds a streaming volume.
    void addStreamingVolume(const StreamingVolume& vol);

    // Removes a streaming volume by index.
    bool removeStreamingVolume(std::size_t index);

    // Returns all streaming volumes.
    const std::vector<StreamingVolume>& streamingVolumes() const;

    // Returns the number of streaming volumes.
    std::size_t streamingVolumeCount() const;

    // ---- Cell management ----

    // Gets or creates a cell at the given grid coordinates.
    // Returns a pointer to the cell (nullptr if partition is disabled).
    WorldPartitionCell* getOrCreateCell(std::int32_t cx, std::int32_t cy,
                                        std::int32_t cz);

    // Gets a cell at the given grid coordinates, or nullptr if not found.
    WorldPartitionCell* getCell(std::int32_t cx, std::int32_t cy,
                                std::int32_t cz);

    // Gets a cell (const), or nullptr if not found.
    const WorldPartitionCell* getCell(std::int32_t cx, std::int32_t cy,
                                      std::int32_t cz) const;

    // Returns true if a cell exists at the given coordinates.
    bool hasCell(std::int32_t cx, std::int32_t cy, std::int32_t cz) const;

    // Sets content for a cell and a layer. Creates the cell if needed.
    // Initializes the layer state to NotLoaded.
    void setCellContent(std::int32_t cx, std::int32_t cy, std::int32_t cz,
                        const std::string& dataLayer);

    // Removes content for a cell and a layer.
    bool removeCellContent(std::int32_t cx, std::int32_t cy,
                           std::int32_t cz, const std::string& dataLayer);

    // Clears all content from a cell.
    bool clearCell(std::int32_t cx, std::int32_t cy, std::int32_t cz);

    // Converts world position to grid coordinates.
    std::int32_t worldToGrid(float worldPos) const;

    // Converts grid coordinates to world position (cell center).
    Vec3 gridToWorld(std::int32_t cx, std::int32_t cy,
                     std::int32_t cz) const;

    // Returns the number of cells in the partition.
    std::size_t cellCount() const;

    // ---- Relevance calculation ----

    // Calculates relevance for all cells based on camera position,
    // streaming volumes, and active data layers. Updates each cell's
    // isRelevant, isInStreamingVolume, and relevance fields.
    // Returns the number of relevant cells.
    std::size_t calculateRelevance(const Vec3& cameraPos,
                                   float cameraRadius = 0.0f);

    // Returns true if a cell is currently relevant.
    bool isCellRelevant(std::int32_t cx, std::int32_t cy,
                        std::int32_t cz) const;

    // Returns true if a cell is in any active streaming volume.
    bool isCellInStreamingVolume(std::int32_t cx, std::int32_t cy,
                                 std::int32_t cz) const;

    // Returns the relevance score of a cell [0, 1].
    float cellRelevance(std::int32_t cx, std::int32_t cy,
                        std::int32_t cz) const;

    // ---- Streaming ----

    // Updates the partition: processes streaming requests, transitions
    // cell states, and issues new load/unload requests based on
    // relevance. Call once per frame.
    // dt is the delta time in seconds.
    void update(float dt);

    // Returns all streaming requests issued.
    const std::vector<StreamingRequest>& pendingRequests() const;

    // Clears the pending requests list.
    void clearRequests();

    // ---- Queries ----

    // Returns all cells that are loaded and relevant.
    std::vector<const WorldPartitionCell*> getRelevantLoadedCells() const;

    // Returns all cells that are visible (loaded + relevant).
    std::vector<const WorldPartitionCell*> getVisibleCells() const;

    // Returns all cells for a specific data layer.
    std::vector<const WorldPartitionCell*> getCellsByLayer(
        const std::string& layer) const;

    // Returns all loaded cells for a specific data layer.
    std::vector<const WorldPartitionCell*> getLoadedCellsByLayer(
        const std::string& layer) const;

    // Returns the number of relevant cells.
    std::size_t relevantCellCount() const;

    // Returns the number of loaded cells.
    std::size_t loadedCellCount() const;

    // Returns the number of visible cells.
    std::size_t visibleCellCount() const;

    // ---- Stats ----

    // Returns a formatted stats string.
    std::string stats() const;

    // ---- Reset ----

    // Clears all cells, data layers, volumes, and requests.
    void reset();

private:
    WorldPartition() = default;
    ~WorldPartition() = default;

    WorldPartition(const WorldPartition&) = delete;
    WorldPartition& operator=(const WorldPartition&) = delete;

    // Computes a cell's AABB from its grid coordinates.
    AABB computeCellBounds(std::int32_t cx, std::int32_t cy,
                           std::int32_t cz) const;

    // Issues a streaming request for a cell + layer.
    std::uint64_t issueRequest(std::int32_t cx, std::int32_t cy,
                               std::int32_t cz, const std::string& layer,
                               bool isLoad, float priority);

    // Calculates the distance from a cell to a point.
    float cellDistanceTo(const WorldPartitionCell& cell,
                         const Vec3& pos) const;

    mutable std::mutex mutex_;

    Vec3 gridOrigin_{};
    float cellSize_ = 100.0f;
    bool enabled_ = true;

    std::unordered_map<std::string, DataLayer> dataLayers_;
    std::unordered_map<std::string, WorldPartitionCell> cells_;
    std::vector<StreamingVolume> volumes_;
    std::vector<StreamingRequest> requests_;

    std::atomic<std::uint64_t> nextRequestId_{1};
    std::atomic<std::size_t> relevantCellCount_{0};
    std::atomic<std::size_t> loadedCellCount_{0};
    std::atomic<std::size_t> visibleCellCount_{0};
};

// ============================================================================
// Inline implementations
// ============================================================================

inline void WorldPartition::addDataLayer(const DataLayer& layer) {
    std::lock_guard<std::mutex> lock(mutex_);
    dataLayers_[layer.name] = layer;
}

inline void WorldPartition::addDataLayer(const std::string& name,
                                         const std::string& desc) {
    DataLayer layer(name, desc);
    addDataLayer(layer);
}

inline DataLayer* WorldPartition::getDataLayer(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = dataLayers_.find(name);
    return it != dataLayers_.end() ? &it->second : nullptr;
}

inline const DataLayer* WorldPartition::getDataLayer(
    const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = dataLayers_.find(name);
    return it != dataLayers_.end() ? &it->second : nullptr;
}

inline bool WorldPartition::hasDataLayer(const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return dataLayers_.find(name) != dataLayers_.end();
}

inline std::vector<std::string> WorldPartition::dataLayerNames() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> names;
    names.reserve(dataLayers_.size());
    for (const auto& [name, _] : dataLayers_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

inline std::size_t WorldPartition::dataLayerCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return dataLayers_.size();
}

inline bool WorldPartition::removeDataLayer(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (dataLayers_.erase(name) == 0) return false;
    // Remove this layer from all cells.
    for (auto& [_, cell] : cells_) {
        cell.layerStates.erase(name);
    }
    // Remove volumes for this layer.
    volumes_.erase(
        std::remove_if(volumes_.begin(), volumes_.end(),
                       [&](const StreamingVolume& v) {
                           return v.dataLayer == name;
                       }),
        volumes_.end());
    return true;
}

inline bool WorldPartition::setDataLayerState(
    const std::string& name, DataLayerState state) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = dataLayers_.find(name);
    if (it == dataLayers_.end()) return false;
    it->second.state = state;
    return true;
}

inline DataLayerState WorldPartition::getDataLayerState(
    const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = dataLayers_.find(name);
    if (it == dataLayers_.end()) return DataLayerState::Inactive;
    return it->second.state;
}

inline bool WorldPartition::setDataLayerDynamic(
    const std::string& name, bool dynamic) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = dataLayers_.find(name);
    if (it == dataLayers_.end()) return false;
    it->second.isDynamic = dynamic;
    return true;
}

inline bool WorldPartition::setDataLayerPriority(
    const std::string& name, float priority) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = dataLayers_.find(name);
    if (it == dataLayers_.end()) return false;
    it->second.priority = priority;
    return true;
}

inline void WorldPartition::addStreamingVolume(const StreamingVolume& vol) {
    std::lock_guard<std::mutex> lock(mutex_);
    volumes_.push_back(vol);
}

inline bool WorldPartition::removeStreamingVolume(std::size_t index) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (index >= volumes_.size()) return false;
    volumes_.erase(volumes_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

inline const std::vector<StreamingVolume>&
WorldPartition::streamingVolumes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return volumes_;
}

inline std::size_t WorldPartition::streamingVolumeCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return volumes_.size();
}

inline AABB WorldPartition::computeCellBounds(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) const {
    float half = cellSize_ * 0.5f;
    Vec3 minCorner(
        gridOrigin_.x + cx * cellSize_ - half,
        gridOrigin_.y + cy * cellSize_ - half,
        gridOrigin_.z + cz * cellSize_ - half);
    Vec3 maxCorner(
        gridOrigin_.x + cx * cellSize_ + half,
        gridOrigin_.y + cy * cellSize_ + half,
        gridOrigin_.z + cz * cellSize_ + half);
    return AABB(minCorner, maxCorner);
}

inline WorldPartitionCell* WorldPartition::getOrCreateCell(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) {
    if (!enabled_) return nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    std::string id = std::to_string(cx) + ":" + std::to_string(cy) + ":" +
                     std::to_string(cz);
    auto it = cells_.find(id);
    if (it != cells_.end()) return &it->second;
    WorldPartitionCell cell(cx, cy, cz);
    cell.worldPosition = gridToWorld(cx, cy, cz);
    cell.bounds = computeCellBounds(cx, cy, cz);
    auto [newIt, _] = cells_.emplace(id, std::move(cell));
    return &newIt->second;
}

inline WorldPartitionCell* WorldPartition::getCell(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string id = std::to_string(cx) + ":" + std::to_string(cy) + ":" +
                     std::to_string(cz);
    auto it = cells_.find(id);
    return it != cells_.end() ? &it->second : nullptr;
}

inline const WorldPartitionCell* WorldPartition::getCell(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string id = std::to_string(cx) + ":" + std::to_string(cy) + ":" +
                     std::to_string(cz);
    auto it = cells_.find(id);
    return it != cells_.end() ? &it->second : nullptr;
}

inline bool WorldPartition::hasCell(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string id = std::to_string(cx) + ":" + std::to_string(cy) + ":" +
                     std::to_string(cz);
    return cells_.find(id) != cells_.end();
}

inline void WorldPartition::setCellContent(
    std::int32_t cx, std::int32_t cy, std::int32_t cz,
    const std::string& dataLayer) {
    auto* cell = getOrCreateCell(cx, cy, cz);
    if (cell) {
        cell->hasContent = true;
        cell->setLayerState(dataLayer, DataLayerState::NotLoaded);
    }
}

inline bool WorldPartition::removeCellContent(
    std::int32_t cx, std::int32_t cy, std::int32_t cz,
    const std::string& dataLayer) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string id = std::to_string(cx) + ":" + std::to_string(cy) + ":" +
                     std::to_string(cz);
    auto it = cells_.find(id);
    if (it == cells_.end()) return false;
    it->second.layerStates.erase(dataLayer);
    if (it->second.layerStates.empty()) {
        it->second.hasContent = false;
    }
    return true;
}

inline bool WorldPartition::clearCell(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string id = std::to_string(cx) + ":" + std::to_string(cy) + ":" +
                     std::to_string(cz);
    auto it = cells_.find(id);
    if (it == cells_.end()) return false;
    it->second.layerStates.clear();
    it->second.hasContent = false;
    return true;
}

inline std::int32_t WorldPartition::worldToGrid(float worldPos) const {
    return static_cast<std::int32_t>(
        std::floor((worldPos - gridOrigin_.x) / cellSize_));
}

inline Vec3 WorldPartition::gridToWorld(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) const {
    return Vec3(
        gridOrigin_.x + (cx + 0.5f) * cellSize_,
        gridOrigin_.y + (cy + 0.5f) * cellSize_,
        gridOrigin_.z + (cz + 0.5f) * cellSize_);
}

inline std::size_t WorldPartition::cellCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return cells_.size();
}

inline float WorldPartition::cellDistanceTo(
    const WorldPartitionCell& cell, const Vec3& pos) const {
    Vec3 diff(
        pos.x - cell.worldPosition.x,
        pos.y - cell.worldPosition.y,
        pos.z - cell.worldPosition.z);
    return std::sqrt(diff.x * diff.x + diff.y * diff.y + diff.z * diff.z);
}

inline std::size_t WorldPartition::calculateRelevance(
    const Vec3& cameraPos, float cameraRadius) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t relevant = 0;

    for (auto& [_, cell] : cells_) {
        cell.isRelevant = false;
        cell.isInStreamingVolume = false;
        cell.relevance = 0.0f;

        if (!cell.hasContent) continue;

        // Check if any active streaming volume covers this cell.
        Vec3 cellCenter = cell.worldPosition;
        for (const auto& vol : volumes_) {
            if (!vol.enabled) continue;
            if (vol.contains(cellCenter)) {
                cell.isInStreamingVolume = true;
                break;
            }
        }

        // If no streaming volume covers this cell, it's not relevant
        // (unless it has an always-loaded layer).
        if (!cell.isInStreamingVolume) {
            // Check for always-loaded layers.
            bool alwaysLoaded = false;
            for (const auto& [layerName, state] : cell.layerStates) {
                auto layerIt = dataLayers_.find(layerName);
                if (layerIt != dataLayers_.end() &&
                    layerIt->second.isAlwaysLoaded) {
                    alwaysLoaded = true;
                    break;
                }
            }
            if (!alwaysLoaded) continue;
        }

        // Calculate distance-based relevance.
        float dist = cellDistanceTo(cell, cameraPos);
        if (cameraRadius > 0.0f && dist > cameraRadius) {
            cell.relevance = 1.0f - (dist - cameraRadius) / cameraRadius;
            cell.relevance = std::max(0.0f, cell.relevance);
        } else {
            cell.relevance = 1.0f;
        }

        cell.isRelevant = cell.relevance > 0.0f;
        if (cell.isRelevant) ++relevant;
    }

    relevantCellCount_.store(relevant);
    return relevant;
}

inline bool WorldPartition::isCellRelevant(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string id = std::to_string(cx) + ":" + std::to_string(cy) + ":" +
                     std::to_string(cz);
    auto it = cells_.find(id);
    return it != cells_.end() && it->second.isRelevant;
}

inline bool WorldPartition::isCellInStreamingVolume(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string id = std::to_string(cx) + ":" + std::to_string(cy) + ":" +
                     std::to_string(cz);
    auto it = cells_.find(id);
    return it != cells_.end() && it->second.isInStreamingVolume;
}

inline float WorldPartition::cellRelevance(
    std::int32_t cx, std::int32_t cy, std::int32_t cz) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string id = std::to_string(cx) + ":" + std::to_string(cy) + ":" +
                     std::to_string(cz);
    auto it = cells_.find(id);
    return it != cells_.end() ? it->second.relevance : 0.0f;
}

inline std::uint64_t WorldPartition::issueRequest(
    std::int32_t cx, std::int32_t cy, std::int32_t cz,
    const std::string& layer, bool isLoad, float priority) {
    std::uint64_t id = nextRequestId_.fetch_add(1);
    StreamingRequest req(cx, cy, cz, layer, isLoad, priority);
    req.id = id;
    requests_.push_back(req);
    return id;
}

inline void WorldPartition::update(float dt) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (!enabled_) {
        requests_.clear();
        return;
    }

    std::size_t loaded = 0;
    std::size_t visible = 0;

    // Process cell state transitions.
    for (auto& [_, cell] : cells_) {
        if (!cell.hasContent) continue;

        bool cellLoaded = false;
        bool cellVisible = false;

        for (const auto& [layerName, state] : cell.layerStates) {
            auto layerIt = dataLayers_.find(layerName);
            if (layerIt == dataLayers_.end()) continue;

            DataLayer& layer = layerIt->second;

            // If layer is inactive, skip.
            if (layer.state == DataLayerState::Inactive) continue;

            DataLayerState& cellState = cell.layerStates[layerName];

            // Load transition: NotLoaded -> Loading -> Loaded -> Visible.
            if (cell.isRelevant && cellState == DataLayerState::NotLoaded) {
                // Issue load request.
                issueRequest(cell.cx, cell.cy, cell.cz, layerName,
                             true, layer.priority);
                cellState = DataLayerState::Loading;
            }

            if (cellState == DataLayerState::Loading) {
                // Simulate streaming progress.
                cell.streamProgress = std::min(1.0f,
                                               cell.streamProgress + dt * 2.0f);
                if (cell.streamProgress >= 1.0f) {
                    cellState = DataLayerState::Loaded;
                }
            }

            if (cellState == DataLayerState::Loaded && cell.isRelevant) {
                cellState = DataLayerState::Visible;
            }

            // Unload transition: Visible -> Unloading -> NotLoaded.
            if (!cell.isRelevant && cellState == DataLayerState::Visible) {
                cellState = DataLayerState::Unloading;
            }

            if (cellState == DataLayerState::Unloading) {
                cell.streamProgress = std::max(0.0f,
                                               cell.streamProgress - dt * 2.0f);
                if (cell.streamProgress <= 0.0f) {
                    cellState = DataLayerState::NotLoaded;
                }
            }

            if (cellState == DataLayerState::Loaded ||
                cellState == DataLayerState::Visible) {
                cellLoaded = true;
            }
            if (cellState == DataLayerState::Visible) {
                cellVisible = true;
            }
        }

        if (cellLoaded) ++loaded;
        if (cellVisible) ++visible;
    }

    loadedCellCount_.store(loaded);
    visibleCellCount_.store(visible);
}

inline const std::vector<StreamingRequest>&
WorldPartition::pendingRequests() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return requests_;
}

inline void WorldPartition::clearRequests() {
    std::lock_guard<std::mutex> lock(mutex_);
    requests_.clear();
}

inline std::vector<const WorldPartitionCell*>
WorldPartition::getRelevantLoadedCells() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<const WorldPartitionCell*> result;
    for (const auto& [_, cell] : cells_) {
        if (cell.hasContent && cell.isRelevant) {
            for (const auto& [_, state] : cell.layerStates) {
                if (state == DataLayerState::Loaded ||
                    state == DataLayerState::Visible) {
                    result.push_back(&cell);
                    break;
                }
            }
        }
    }
    return result;
}

inline std::vector<const WorldPartitionCell*>
WorldPartition::getVisibleCells() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<const WorldPartitionCell*> result;
    for (const auto& [_, cell] : cells_) {
        if (cell.hasContent) {
            for (const auto& [_, state] : cell.layerStates) {
                if (state == DataLayerState::Visible) {
                    result.push_back(&cell);
                    break;
                }
            }
        }
    }
    return result;
}

inline std::vector<const WorldPartitionCell*>
WorldPartition::getCellsByLayer(const std::string& layer) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<const WorldPartitionCell*> result;
    for (const auto& [_, cell] : cells_) {
        if (cell.hasContent && cell.layerStates.count(layer) > 0) {
            result.push_back(&cell);
        }
    }
    return result;
}

inline std::vector<const WorldPartitionCell*>
WorldPartition::getLoadedCellsByLayer(const std::string& layer) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<const WorldPartitionCell*> result;
    for (const auto& [_, cell] : cells_) {
        if (cell.hasContent) {
            auto it = cell.layerStates.find(layer);
            if (it != cell.layerStates.end() &&
                (it->second == DataLayerState::Loaded ||
                 it->second == DataLayerState::Visible)) {
                result.push_back(&cell);
            }
        }
    }
    return result;
}

inline std::size_t WorldPartition::relevantCellCount() const {
    return relevantCellCount_.load();
}

inline std::size_t WorldPartition::loadedCellCount() const {
    return loadedCellCount_.load();
}

inline std::size_t WorldPartition::visibleCellCount() const {
    return visibleCellCount_.load();
}

inline std::string WorldPartition::stats() const {
    std::ostringstream os;
    os << "=== World Partition Stats ===\n";
    os << "Enabled:     " << (enabled_ ? "yes" : "no") << "\n";
    os << "Cell size:   " << cellSize_ << " units\n";
    os << "Grid origin: (" << gridOrigin_.x << ", " << gridOrigin_.y
       << ", " << gridOrigin_.z << ")\n";
    os << "Cells:       " << cells_.size() << "\n";
    os << "Relevant:    " << relevantCellCount_.load() << "\n";
    os << "Loaded:      " << loadedCellCount_.load() << "\n";
    os << "Visible:     " << visibleCellCount_.load() << "\n";
    os << "Data layers: " << dataLayers_.size() << "\n";
    os << "Volumes:     " << volumes_.size() << "\n";
    os << "Requests:    " << requests_.size() << "\n";

    if (!dataLayers_.empty()) {
        os << "--- Data Layers ---\n";
        for (const auto& [name, layer] : dataLayers_) {
            os << "  " << name << ": " << dataLayerStateName(layer.state)
               << " (priority: " << layer.priority << ")\n";
        }
    }

    os << "============================\n";
    return os.str();
}

inline void WorldPartition::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    cells_.clear();
    dataLayers_.clear();
    volumes_.clear();
    requests_.clear();
    relevantCellCount_.store(0);
    loadedCellCount_.store(0);
    visibleCellCount_.store(0);
    gridOrigin_ = Vec3{};
    cellSize_ = 100.0f;
    enabled_ = true;
}

} // namespace fm
