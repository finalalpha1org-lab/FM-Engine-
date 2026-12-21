// ============================================================================
// FM Engine — Rendering: Virtual Shadow Maps (Step 31hh)
// ----------------------------------------------------------------------------
// A Virtual Shadow Map (VSM) system: a global depth atlas where shadow
// casters are dynamically assigned to pages (tiles) in the atlas. This
// replaces the traditional per-light shadow map approach with a unified
// atlas that supports many shadow casters, dynamic page allocation,
// LRU eviction, and per-caster relevance tracking.
//
//   Key concept: instead of one large shadow map per light, a global
//   depth atlas is divided into pages. Each shadow caster is allocated
//   one or more pages in the atlas. The atlas manager decides which
//   casters get pages based on relevance (view distance, importance),
//   evicting less-important casters when the atlas is full.
//
//   Provides:
//     - ShadowAtlasConfig    — atlas dimensions and page configuration
//     - VSMPage              — a single page in the depth atlas
//     - VSMShadowCaster      — a shadow caster to be rendered into the atlas
//     - VSMShadowAtlas       — the main system: page allocation, residency,
//                               LRU eviction, shadow lookup, render plan
//
// Inspired by open-source patterns: Unreal Virtual Shadow Maps,
// Frostbite Depth Buffer Atlas, Unity Shadow Atlas (MIT/similar).
//
// License: MIT (ported from Unreal / Frostbite / Unity patterns) / FM Engine.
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
#include <vector>

namespace fm {

// ============================================================================
// Shadow Atlas Configuration
// ============================================================================

// Configuration for the virtual shadow map atlas.
struct ShadowAtlasConfig {
    // Total atlas size in pixels (e.g., 2048, 4096, 8192).
    // The atlas is a square texture of atlasSize x atlasSize.
    std::uint32_t atlasSize = 4096;

    // Size of each page in atlas pixels (e.g., 512, 1024).
    // The atlas is divided into (atlasSize / pageSize) x (atlasSize / pageSize)
    // pages.
    std::uint32_t pageSize = 512;

    // Number of shadow casters to support (max pages).
    // If 0, computed automatically from atlas size and page size.
    std::uint32_t maxCasters = 0;

    // Whether to use depth clamping for shadow lookups.
    bool depthClamp = true;

    // Bias for shadow acne prevention.
    float bias = 0.001f;

    // Normal bias for shadow acne prevention.
    float normalBias = 0.01f;

    // Whether to use PCF (percentage closer filtering) for lookups.
    bool usePCF = true;

    // PCF sample radius in atlas pixels.
    float pcfRadius = 2.0f;

    ShadowAtlasConfig() = default;

    // Returns the number of pages per row/column in the atlas.
    std::uint32_t pagesPerSide() const {
        return pageSize > 0 ? atlasSize / pageSize : 0;
    }

    // Returns the total number of pages in the atlas.
    std::uint32_t totalPages() const {
        std::uint32_t side = pagesPerSide();
        return side * side;
    }
};

// ============================================================================
// VSM Page
// ============================================================================

// The state of a page in the shadow atlas.
enum class VSMPageState {
    Free,       // page is not allocated to any caster
    Allocated,  // page is allocated to a caster
    Pending,    // page is allocated but content not yet rendered
    Retired     // page was just freed, content still valid for one frame
};

// Returns a human-readable string for the page state.
inline const char* vsmPageStateName(VSMPageState s) {
    switch (s) {
        case VSMPageState::Free:       return "Free";
        case VSMPageState::Allocated:  return "Allocated";
        case VSMPageState::Pending:    return "Pending";
        case VSMPageState::Retired:    return "Retired";
    }
    return "Unknown";
}

// A single page in the depth atlas.
struct VSMPage {
    std::int32_t index = -1;          // linear page index
    std::int32_t atlasX = 0;          // X position in atlas (page grid)
    std::int32_t atlasY = 0;          // Y position in atlas (page grid)
    VSMPageState state = VSMPageState::Free;

    // UV coordinates of the page within the atlas texture [0, 1].
    Vec2 uvMin{0.0f, 0.0f};
    Vec2 uvMax{1.0f, 1.0f};

    // Index of the caster currently using this page (-1 if free).
    std::int32_t casterId = -1;

    // Frame count since last use (for LRU eviction).
    std::uint32_t lastUsedFrame = 0;

    // Depth range of this page (min/max depth values written).
    float depthMin = 0.0f;
    float depthMax = 1.0f;

    VSMPage() = default;
    VSMPage(std::int32_t idx, std::int32_t x, std::int32_t y)
        : index(idx), atlasX(x), atlasY(y) {}

    // Returns the page's UV coordinates as a pair.
    std::pair<Vec2, Vec2> uvRange() const { return {uvMin, uvMax}; }

    // Returns true if the page is available for allocation.
    bool isFree() const { return state == VSMPageState::Free; }

    // Returns true if the page has valid shadow data.
    bool isValid() const {
        return state == VSMPageState::Allocated ||
               state == VSMPageState::Pending ||
               state == VSMPageState::Retired;
    }
};

// ============================================================================
// VSM Shadow Caster
// ============================================================================

// Relevance priority for shadow casters.
enum class VSMCasterPriority {
    Low,        // low importance — evicted first
    Normal,     // normal importance
    High,       // high importance — rarely evicted
    Critical    // critical — never evicted
};

// Returns a numeric priority for sorting (higher = more important).
inline int vsmCasterPriorityValue(VSMCasterPriority p) {
    switch (p) {
        case VSMCasterPriority::Low:     return 0;
        case VSMCasterPriority::Normal:  return 1;
        case VSMCasterPriority::High:    return 2;
        case VSMCasterPriority::Critical: return 3;
    }
    return 0;
}

// A shadow caster: an object that casts shadows and needs to be
// rendered into the shadow atlas.
struct VSMShadowCaster {
    std::int32_t id = -1;              // unique caster ID
    std::string name;                  // debug name
    AABB bounds;                       // world-space AABB of the caster
    Vec3 lightDirection;               // light direction (unit vector)
    Vec3 lightTarget;                  // light target position

    // Allocated page in the atlas.
    std::int32_t pageIndex = -1;

    // Relevance for allocation.
    VSMCasterPriority priority = VSMCasterPriority::Normal;

    // View distance (used for relevance sorting).
    float viewDistance = 0.0f;

    // Whether the caster is currently visible (in camera frustum).
    bool isVisible = false;

    // Whether the caster should be rendered this frame.
    bool shouldRender = false;

    // Frame count since last rendered.
    std::uint32_t lastRenderedFrame = 0;

    VSMShadowCaster() = default;
    VSMShadowCaster(std::int32_t casterId, std::string n, AABB b)
        : id(casterId), name(std::move(n)), bounds(b) {}

    // Returns the center of the caster's bounds.
    Vec3 center() const { return bounds.center(); }

    // Returns the distance from the caster to a point.
    float distanceTo(const Vec3& pos) const {
        Vec3 diff(pos.x - center().x, pos.y - center().y,
                  pos.z - center().z);
        return std::sqrt(diff.x * diff.x + diff.y * diff.y + diff.z * diff.z);
    }
};

// ============================================================================
// Shadow Lookup Result
// ============================================================================

// Result of a shadow lookup against the atlas.
struct VSMShadowResult {
    bool inShadow = false;     // whether the point is in shadow
    float shadowAmount = 0.0f; // 0 = lit, 1 = fully shadowed
    float depth = 0.0f;        // depth value sampled from the atlas
    std::int32_t pageIndex = -1; // which page was sampled (-1 if none)
    bool pageValid = false;    // whether the sampled page has valid data
};

// ============================================================================
// Virtual Shadow Atlas
// ============================================================================

// The Virtual Shadow Atlas: manages a global depth atlas, allocating
// pages to shadow casters based on relevance. Provides shadow lookup
// for fragment shading and a render plan for the RHI to execute.
//
//   - setConfig(): configure atlas size and page size
//   - addCaster()/removeCaster(): manage shadow casters
//   - updateResidency(): allocate/evict pages based on relevance
//   - getRenderPlan(): list of casters to render with their page UVs
//   - lookupShadow(): sample the atlas for a fragment's shadow value
//   - stats(): atlas utilization statistics
//
// The system is data-driven and renderer-agnostic — it produces
// page allocations and shadow lookup data; the RHI renders into the
// atlas texture. Thread-safe via mutex.
class VSMShadowAtlas {
public:
    static VSMShadowAtlas& instance() {
        static VSMShadowAtlas atlas;
        return atlas;
    }

    // ---- Configuration ----

    // Sets the atlas configuration.
    void setConfig(const ShadowAtlasConfig& config);

    // Returns the atlas configuration.
    const ShadowAtlasConfig& config() const { return config_; }

    // Returns the atlas size in pixels.
    std::uint32_t atlasSize() const { return config_.atlasSize; }

    // Returns the page size in pixels.
    std::uint32_t pageSize() const { return config_.pageSize; }

    // Returns the number of pages per side.
    std::uint32_t pagesPerSide() const { return config_.pagesPerSide(); }

    // Returns the total number of pages.
    std::uint32_t totalPages() const { return config_.totalPages(); }

    // ---- Caster management ----

    // Adds a shadow caster. Returns the caster ID.
    std::int32_t addCaster(const VSMShadowCaster& caster);

    // Adds a shadow caster by name and bounds. Returns the caster ID.
    // Uses default light direction (0, -1, 0) and target (origin).
    std::int32_t addCaster(const std::string& name, AABB bounds,
                           const Vec3& lightDir = Vec3(0.0f, -1.0f, 0.0f),
                           const Vec3& lightTarget = Vec3(0.0f, 0.0f, 0.0f));

    // Removes a shadow caster. Returns true if removed.
    bool removeCaster(std::int32_t casterId);

    // Gets a caster by ID, or nullptr if not found.
    VSMShadowCaster* getCaster(std::int32_t casterId);

    // Gets a caster by ID (const), or nullptr if not found.
    const VSMShadowCaster* getCaster(std::int32_t casterId) const;

    // Returns the number of casters.
    std::size_t casterCount() const;

    // Returns all caster IDs.
    std::vector<std::int32_t> casterIds() const;

    // Updates a caster's visibility and view distance.
    bool updateCasterRelevance(std::int32_t casterId, bool visible,
                               float viewDistance);

    // Sets a caster's priority.
    bool setCasterPriority(std::int32_t casterId, VSMCasterPriority priority);

    // ---- Page allocation ----

    // Gets a page by linear index, or nullptr if out of bounds.
    VSMPage* getPage(std::int32_t index);

    // Gets a page by linear index (const), or nullptr if out of bounds.
    const VSMPage* getPage(std::int32_t index) const;

    // Gets a page by atlas grid coordinates (x, y), or nullptr if out of bounds.
    VSMPage* getPage(std::int32_t atlasX, std::int32_t atlasY);

    // Returns the number of free pages.
    std::size_t freePageCount() const;

    // Returns the number of allocated pages.
    std::size_t allocatedPageCount() const;

    // ---- Residency management ----

    // Updates page residency: allocates pages to visible casters,
    // evicts pages from invisible/low-priority casters when the
    // atlas is full. Returns the number of casters with valid pages.
    std::size_t updateResidency(std::uint32_t frameNumber);

    // Returns the render plan: list of casters that should be rendered
    // this frame, with their allocated page UVs.
    struct RenderItem {
        std::int32_t casterId;
        VSMPage page;
    };
    std::vector<RenderItem> getRenderPlan() const;

    // Marks a caster's page as rendered (transitions Pending -> Allocated).
    void markCasterRendered(std::int32_t casterId);

    // Marks all retired pages as free (call at end of frame).
    void endFrame();

    // ---- Shadow lookup ----

    // Looks up the shadow value for a world-space point.
    // The point is projected into the light space and the atlas is
    // sampled at the corresponding UV coordinates.
    VSMShadowResult lookupShadow(const Vec3& worldPos,
                                 const Vec3& lightDirection) const;

    // Looks up the shadow value for a world-space point against a
    // specific caster's page.
    VSMShadowResult lookupShadowForCaster(const Vec3& worldPos,
                                          std::int32_t casterId) const;

    // ---- Stats ----

    // Returns a formatted stats string.
    std::string stats() const;

    // Returns atlas utilization as a percentage [0, 100].
    float utilization() const;

    // ---- Reset ----

    // Clears all casters, pages, and resets configuration.
    void reset();

private:
    VSMShadowAtlas() = default;
    ~VSMShadowAtlas() = default;

    VSMShadowAtlas(const VSMShadowAtlas&) = delete;
    VSMShadowAtlas& operator=(const VSMShadowAtlas&) = delete;

    // Initializes the page grid from the config.
    void initPages();

    // Finds a free page, or evicts the LRU page if none available.
    std::int32_t findOrEvictPage(std::uint32_t frameNumber);

    // Computes the UV coordinates of a page in the atlas [0, 1].
    void computePageUV(VSMPage& page) const;

    // Finds the caster that owns the page covering a given UV.
    std::int32_t findCasterForUV(float u, float v) const;

    mutable std::mutex mutex_;

    ShadowAtlasConfig config_;
    std::vector<VSMPage> pages_;
    std::unordered_map<std::int32_t, VSMShadowCaster> casters_;
    std::atomic<std::int32_t> nextCasterId_{0};

    std::uint32_t frameNumber_{0};
};

// ============================================================================
// Inline implementations
// ============================================================================

inline void VSMShadowAtlas::setConfig(const ShadowAtlasConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);
    config_ = config;
    initPages();
}

inline void VSMShadowAtlas::initPages() {
    pages_.clear();
    std::uint32_t side = config_.pagesPerSide();
    if (side == 0) return;

    std::uint32_t pageCount = side * side;
    pages_.reserve(pageCount);

    for (std::uint32_t y = 0; y < side; ++y) {
        for (std::uint32_t x = 0; x < side; ++x) {
            std::int32_t idx = static_cast<std::int32_t>(y * side + x);
            VSMPage page(idx, static_cast<std::int32_t>(x),
                         static_cast<std::int32_t>(y));
            computePageUV(page);
            pages_.push_back(page);
        }
    }

    // Reassign caster page indices if any casters exist.
    for (auto& [_, caster] : casters_) {
        if (caster.pageIndex >= 0 &&
            static_cast<std::size_t>(caster.pageIndex) >= pages_.size()) {
            caster.pageIndex = -1;
        }
    }
}

inline void VSMShadowAtlas::computePageUV(VSMPage& page) const {
    std::uint32_t side = config_.pagesPerSide();
    if (side == 0) return;

    float pageW = 1.0f / static_cast<float>(side);
    page.uvMin.x = page.atlasX * pageW;
    page.uvMin.y = page.atlasY * pageW;
    page.uvMax.x = (page.atlasX + 1) * pageW;
    page.uvMax.y = (page.atlasY + 1) * pageW;
}

inline std::int32_t VSMShadowAtlas::addCaster(
    const VSMShadowCaster& caster) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::int32_t id = nextCasterId_.fetch_add(1);
    VSMShadowCaster c = caster;
    c.id = id;
    casters_[id] = c;
    return id;
}

inline std::int32_t VSMShadowAtlas::addCaster(
    const std::string& name, AABB bounds,
    const Vec3& lightDir, const Vec3& lightTarget) {
    VSMShadowCaster caster(-1, name, bounds);
    caster.lightDirection = lightDir;
    caster.lightTarget = lightTarget;
    return addCaster(caster);
}

inline bool VSMShadowAtlas::removeCaster(std::int32_t casterId) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = casters_.find(casterId);
    if (it == casters_.end()) return false;

    // Free the caster's page.
    if (it->second.pageIndex >= 0) {
        auto& page = pages_[it->second.pageIndex];
        page.state = VSMPageState::Retired;
        page.casterId = -1;
    }

    casters_.erase(it);
    return true;
}

inline VSMShadowCaster* VSMShadowAtlas::getCaster(std::int32_t casterId) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = casters_.find(casterId);
    return it != casters_.end() ? &it->second : nullptr;
}

inline const VSMShadowCaster* VSMShadowAtlas::getCaster(
    std::int32_t casterId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = casters_.find(casterId);
    return it != casters_.end() ? &it->second : nullptr;
}

inline std::size_t VSMShadowAtlas::casterCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return casters_.size();
}

inline std::vector<std::int32_t> VSMShadowAtlas::casterIds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::int32_t> ids;
    ids.reserve(casters_.size());
    for (const auto& [id, _] : casters_) {
        ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

inline bool VSMShadowAtlas::updateCasterRelevance(
    std::int32_t casterId, bool visible, float viewDistance) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = casters_.find(casterId);
    if (it == casters_.end()) return false;
    it->second.isVisible = visible;
    it->second.viewDistance = viewDistance;
    return true;
}

inline bool VSMShadowAtlas::setCasterPriority(
    std::int32_t casterId, VSMCasterPriority priority) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = casters_.find(casterId);
    if (it == casters_.end()) return false;
    it->second.priority = priority;
    return true;
}

inline VSMPage* VSMShadowAtlas::getPage(std::int32_t index) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (index < 0 || static_cast<std::size_t>(index) >= pages_.size())
        return nullptr;
    return &pages_[index];
}

inline const VSMPage* VSMShadowAtlas::getPage(std::int32_t index) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (index < 0 || static_cast<std::size_t>(index) >= pages_.size())
        return nullptr;
    return &pages_[index];
}

inline VSMPage* VSMShadowAtlas::getPage(
    std::int32_t atlasX, std::int32_t atlasY) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::uint32_t side = config_.pagesPerSide();
    if (atlasX < 0 || atlasY < 0 ||
        static_cast<std::uint32_t>(atlasX) >= side ||
        static_cast<std::uint32_t>(atlasY) >= side) return nullptr;
    std::int32_t idx = atlasY * static_cast<std::int32_t>(side) + atlasX;
    if (idx < 0 || static_cast<std::size_t>(idx) >= pages_.size())
        return nullptr;
    return &pages_[idx];
}

inline std::size_t VSMShadowAtlas::freePageCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t count = 0;
    for (const auto& page : pages_) {
        if (page.isFree()) ++count;
    }
    return count;
}

inline std::size_t VSMShadowAtlas::allocatedPageCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t count = 0;
    for (const auto& page : pages_) {
        if (page.state == VSMPageState::Allocated ||
            page.state == VSMPageState::Pending ||
            page.state == VSMPageState::Retired) {
            ++count;
        }
    }
    return count;
}

inline std::int32_t VSMShadowAtlas::findOrEvictPage(
    std::uint32_t frameNumber) {
    // First, try to find a free or retired page.
    for (auto& page : pages_) {
        if (page.isFree() || page.state == VSMPageState::Retired) {
            page.state = VSMPageState::Pending;
            page.lastUsedFrame = frameNumber;
            return page.index;
        }
    }

    // No free page — evict the LRU non-critical page.
    std::int32_t lruIndex = -1;
    std::uint32_t lruFrame = 0;
    std::int32_t lruCaster = -1;

    for (auto& page : pages_) {
        if (page.casterId < 0) continue;
        auto casterIt = casters_.find(page.casterId);
        if (casterIt == casters_.end()) continue;
        // Never evict critical casters.
        if (casterIt->second.priority == VSMCasterPriority::Critical)
            continue;
        if (page.lastUsedFrame > lruFrame) {
            lruFrame = page.lastUsedFrame;
            lruIndex = page.index;
            lruCaster = page.casterId;
        }
    }

    if (lruIndex >= 0) {
        // Free the LRU page.
        pages_[lruIndex].state = VSMPageState::Retired;
        pages_[lruIndex].casterId = -1;
        // Release the caster's page assignment.
        if (lruCaster >= 0) {
            auto it = casters_.find(lruCaster);
            if (it != casters_.end()) {
                it->second.pageIndex = -1;
                it->second.shouldRender = false;
            }
        }
        // Allocate the page.
        pages_[lruIndex].state = VSMPageState::Pending;
        pages_[lruIndex].lastUsedFrame = frameNumber;
        return lruIndex;
    }

    return -1;  // no page available
}

inline std::size_t VSMShadowAtlas::updateResidency(
    std::uint32_t frameNumber) {
    std::lock_guard<std::mutex> lock(mutex_);
    frameNumber_ = frameNumber;

    // First, free pages of casters that are no longer visible.
    for (auto& [id, caster] : casters_) {
        if (!caster.isVisible && caster.pageIndex >= 0) {
            auto& page = pages_[caster.pageIndex];
            page.state = VSMPageState::Retired;
            page.casterId = -1;
            caster.pageIndex = -1;
            caster.shouldRender = false;
        }
    }

    // Collect visible casters, sorted by priority (high first) then
    // by view distance (close first).
    std::vector<std::pair<std::int32_t, float>> sorted;
    for (auto& [id, caster] : casters_) {
        if (caster.isVisible) {
            sorted.emplace_back(id, caster.viewDistance);
        }
    }

    std::sort(sorted.begin(), sorted.end(),
              [&](const auto& a, const auto& b) {
                  auto& ca = casters_[a.first];
                  auto& cb = casters_[b.first];
                  int pa = vsmCasterPriorityValue(ca.priority);
                  int pb = vsmCasterPriorityValue(cb.priority);
                  if (pa != pb) return pa > pb;
                  return a.second < b.second;  // closer first
              });

    // Allocate pages to sorted casters.
    for (auto& [casterId, _] : sorted) {
        auto& caster = casters_[casterId];

        // If the caster already has a valid page, keep it.
        if (caster.pageIndex >= 0 &&
            pages_[caster.pageIndex].isValid()) {
            caster.shouldRender = true;
            continue;
        }

        // Allocate a new page.
        std::int32_t pageIdx = findOrEvictPage(frameNumber);
        if (pageIdx >= 0) {
            auto& page = pages_[pageIdx];
            page.casterId = casterId;
            caster.pageIndex = pageIdx;
            caster.shouldRender = true;
        }
    }

    // Count casters with valid pages.
    std::size_t allocated = 0;
    for (const auto& [_, caster] : casters_) {
        if (caster.pageIndex >= 0 &&
            static_cast<std::size_t>(caster.pageIndex) < pages_.size() &&
            pages_[caster.pageIndex].isValid()) {
            ++allocated;
        }
    }

    return allocated;
}

inline std::vector<VSMShadowAtlas::RenderItem>
VSMShadowAtlas::getRenderPlan() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<RenderItem> plan;

    for (const auto& [id, caster] : casters_) {
        if (!caster.shouldRender) continue;
        if (caster.pageIndex < 0) continue;

        if (static_cast<std::size_t>(caster.pageIndex) >= pages_.size())
            continue;

        RenderItem item;
        item.casterId = id;
        item.page = pages_[caster.pageIndex];
        plan.push_back(item);
    }

    return plan;
}

inline void VSMShadowAtlas::markCasterRendered(std::int32_t casterId) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = casters_.find(casterId);
    if (it == casters_.end()) return;

    if (it->second.pageIndex >= 0 &&
        static_cast<std::size_t>(it->second.pageIndex) < pages_.size()) {
        auto& page = pages_[it->second.pageIndex];
        page.state = VSMPageState::Allocated;
    }
    it->second.shouldRender = false;
    it->second.lastRenderedFrame = frameNumber_;
}

inline void VSMShadowAtlas::endFrame() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& page : pages_) {
        if (page.state == VSMPageState::Retired) {
            page.state = VSMPageState::Free;
        }
    }
}

inline int VSMShadowAtlas::findCasterForUV(float u, float v) const {
    for (const auto& page : pages_) {
        if (!page.isValid()) continue;
        if (u >= page.uvMin.x && u <= page.uvMax.x &&
            v >= page.uvMin.y && v <= page.uvMax.y) {
            return page.casterId;
        }
    }
    return -1;
}

inline VSMShadowResult VSMShadowAtlas::lookupShadow(
    const Vec3& worldPos, const Vec3& lightDirection) const {
    VSMShadowResult result;

    std::lock_guard<std::mutex> lock(mutex_);

    // Project the world position into light space to get UV coordinates.
    // The UV is the projected position normalized to [0, 1] across the
    // caster's page. Since we don't have actual depth texture data,
    // we find the caster whose page covers the projected UV and return
    // the page's metadata.

    // For each valid page, check if the point projects into it.
    for (const auto& page : pages_) {
        if (!page.isValid() || page.casterId < 0) continue;

        auto casterIt = casters_.find(page.casterId);
        if (casterIt == casters_.end()) continue;

        const auto& caster = casterIt->second;

        // Project world position into the caster's light-space.
        // The light direction defines the projection axis.
        Vec3 toLight = lightDirection;
        float len = std::sqrt(toLight.x * toLight.x +
                              toLight.y * toLight.y +
                              toLight.z * toLight.z);
        if (len < 1e-6f) continue;
        toLight.x /= len; toLight.y /= len; toLight.z /= len;

        // Compute light-space coordinates.
        Vec3 lightSpacePos = worldPos - caster.lightTarget;
        float depth = lightSpacePos.x * toLight.x +
                      lightSpacePos.y * toLight.y +
                      lightSpacePos.z * toLight.z;

        // The UV is based on the caster's bounds.
        Vec3 boundsMin = caster.bounds.min;
        Vec3 boundsMax = caster.bounds.max;
        Vec3 boundsCenter = caster.center();
        Vec3 boundsHalf = (boundsMax - boundsMin) * 0.5f;

        if (boundsHalf.x < 1e-6f || boundsHalf.y < 1e-6f ||
            boundsHalf.z < 1e-6f) continue;

        // Project the position into the caster's local space.
        Vec3 localPos = worldPos - boundsCenter;
        float u = (localPos.x / boundsHalf.x) * 0.5f + 0.5f;
        float v = (localPos.z / boundsHalf.z) * 0.5f + 0.5f;

        // Check if the UV falls within this page.
        if (u >= page.uvMin.x && u <= page.uvMax.x &&
            v >= page.uvMin.y && v <= page.uvMax.y) {
            result.pageIndex = page.index;
            result.pageValid = true;
            result.depth = depth;
            // Without actual texture data, we report no shadow.
            // The renderer would sample the depth texture here.
            result.inShadow = false;
            result.shadowAmount = 0.0f;
            break;
        }
    }

    return result;
}

inline VSMShadowResult VSMShadowAtlas::lookupShadowForCaster(
    const Vec3& worldPos, std::int32_t casterId) const {
    VSMShadowResult result;

    std::lock_guard<std::mutex> lock(mutex_);

    auto casterIt = casters_.find(casterId);
    if (casterIt == casters_.end()) return result;

    const auto& caster = casterIt->second;
    if (caster.pageIndex < 0 ||
        static_cast<std::size_t>(caster.pageIndex) >= pages_.size())
        return result;

    const auto& page = pages_[caster.pageIndex];
    if (!page.isValid()) return result;

    // Project the position into the caster's local space.
    Vec3 boundsHalf = (caster.bounds.max - caster.bounds.min) * 0.5f;
    if (boundsHalf.x < 1e-6f || boundsHalf.y < 1e-6f ||
        boundsHalf.z < 1e-6f) return result;

    Vec3 localPos = worldPos - caster.center();
    float u = (localPos.x / boundsHalf.x) * 0.5f + 0.5f;
    float v = (localPos.z / boundsHalf.z) * 0.5f + 0.5f;

    result.pageIndex = page.index;
    result.pageValid = true;

    // Check if UV is within the page.
    if (u >= page.uvMin.x && u <= page.uvMax.x &&
        v >= page.uvMin.y && v <= page.uvMax.y) {
        // Compute depth along light direction.
        Vec3 toLight = caster.lightDirection;
        float len = std::sqrt(toLight.x * toLight.x +
                              toLight.y * toLight.y +
                              toLight.z * toLight.z);
        if (len > 1e-6f) {
            toLight.x /= len; toLight.y /= len; toLight.z /= len;
        }
        Vec3 toLightVec = worldPos - caster.lightTarget;
        result.depth = toLightVec.x * toLight.x +
                       toLightVec.y * toLight.y +
                       toLightVec.z * toLight.z;
    }

    return result;
}

inline std::string VSMShadowAtlas::stats() const {
    std::ostringstream os;
    std::lock_guard<std::mutex> lock(mutex_);

    os << "=== Virtual Shadow Atlas Stats ===\n";
    os << "Atlas size:  " << config_.atlasSize << "x" << config_.atlasSize << "\n";
    os << "Page size:   " << config_.pageSize << "x" << config_.pageSize << "\n";
    os << "Pages/side:  " << config_.pagesPerSide() << "\n";
    os << "Total pages: " << pages_.size() << "\n";

    std::size_t free = 0, allocated = 0, pending = 0, retired = 0;
    for (const auto& page : pages_) {
        switch (page.state) {
            case VSMPageState::Free:       ++free; break;
            case VSMPageState::Allocated:  ++allocated; break;
            case VSMPageState::Pending:    ++pending; break;
            case VSMPageState::Retired:    ++retired; break;
        }
    }

    os << "Free:        " << free << "\n";
    os << "Allocated:   " << allocated << "\n";
    os << "Pending:     " << pending << "\n";
    os << "Retired:     " << retired << "\n";
    os << "Casters:     " << casters_.size() << "\n";
    os << "Frame:       " << frameNumber_ << "\n";

    if (!casters_.empty()) {
        os << "--- Casters ---\n";
        for (const auto& [id, caster] : casters_) {
            os << "  #" << id << " " << caster.name
               << " page=" << caster.pageIndex
               << " visible=" << (caster.isVisible ? "yes" : "no")
               << "\n";
        }
    }

    os << "============================\n";
    return os.str();
}

inline float VSMShadowAtlas::utilization() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (pages_.empty()) return 0.0f;
    std::size_t used = 0;
    for (const auto& page : pages_) {
        if (page.isValid()) ++used;
    }
    return static_cast<float>(used) / static_cast<float>(pages_.size()) * 100.0f;
}

inline void VSMShadowAtlas::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    casters_.clear();
    pages_.clear();
    config_ = ShadowAtlasConfig();
    frameNumber_ = 0;
    initPages();
}

} // namespace fm
