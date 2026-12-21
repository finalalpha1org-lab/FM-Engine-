// ============================================================================
// FM Engine — ECS Archetype Optimization (Option N)
// ----------------------------------------------------------------------------
// Archetype-based ECS storage that complements the existing SparseSet-based
// Registry (engine/ecs/ECS.h, EnTT-style). While the SparseSet Registry
// stores each component type in its own SparseSet, archetype-based storage
// groups entities that share the exact same set of component types into a
// single contiguous array — the industry standard for cache-friendly entity
// iteration in modern game engines (Unity DOTS, EnTT, flecs).
//
//   * ArchetypeKey        — a sorted type-ID signature identifying a unique
//                           component combination. Two entities with the
//                           same ArchetypeKey share the same archetype.
//   * ArchetypeChunk      — a fixed-capacity block within an archetype.
//                           Stores entity indices and parallel std::any
//                           component columns. Entities are contiguous
//                           within a chunk. New chunks are allocated on
//                           demand when a chunk fills up.
//   * Archetype           — a collection of chunks holding entities with
//                           a specific component signature. Each component
//                           type has a parallel column of std::any,
//                           enabling O(1) typed access via any_cast.
//   * ArchetypeStore      — the archetype manager: maps ArchetypeKeys to
//                           Archetypes, manages entity creation, component
//                           add/remove (which migrates entities between
//                           archetypes), and provides fast iteration.
//   * EntityQuery         — a cached iteration handle over entities with a
//                           specific component signature. Iterates in
//                           archetype order (all matching entities are
//                           contiguous within their chunks).
//   * EntityBuffer        — deferred entity creation/destruction buffer.
//                           Deferred operations are recorded and applied
//                           at flush time, preventing mid-iteration
//                           modification hazards.
//
// Key design decisions:
//   1. Entities in an archetype are stored contiguously within chunks.
//      Component access is O(1): entity index within chunk → column array.
//   2. When a component is added to an entity, the entity is moved from
//      its current archetype to a new archetype that includes the new
//      component. When a component is removed, the entity is moved to
//      an archetype without it. Data is moved (not copied) via std::any.
//   3. Chunk capacity is configurable (default 1024). New chunks are
//      allocated on demand.
//   4. EntityQuery caches the resolved archetype for fast iteration.
//   5. EntityBuffer allows safe batched creation/destruction during
//      iteration — operations are deferred and applied at flush().
//
// Open Source references (all MIT):
//   - EnTT (MIT)             — archetype concept and chunking strategy
//   - Unity DOTS             — archetype-based entity storage
//   - flecs (MIT)            — world/archetype management patterns
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../ecs/Entity.h"

#include <any>
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <memory>
#include <type_traits>
#include <tuple>
#include <utility>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Type ID — unique ID per component type
// ============================================================================

namespace ecs_detail {
inline std::uint32_t& typeIdCounter() {
    static std::uint32_t counter = 0;
    return counter;
}
}

template <typename T>
struct ComponentTypeId {
    static std::uint32_t value() {
        static const std::uint32_t id = ecs_detail::typeIdCounter()++;
        return id;
    }
};

// ============================================================================
// ArchetypeKey — sorted type-ID signature for a component combination
// ============================================================================

struct ArchetypeKey {
    std::vector<std::uint32_t> types;

    void add(std::uint32_t typeId) {
        types.push_back(typeId);
        sortUnique();
    }

    void sortUnique() {
        std::sort(types.begin(), types.end());
        types.erase(std::unique(types.begin(), types.end()), types.end());
    }

    bool operator==(const ArchetypeKey& other) const {
        return types == other.types;
    }
    bool operator!=(const ArchetypeKey& other) const {
        return !(*this == other);
    }

    std::size_t size() const { return types.size(); }
    bool empty() const { return types.empty(); }
    std::uint32_t at(std::size_t i) const { return types[i]; }

    bool includes(std::uint32_t typeId) const {
        return std::binary_search(types.begin(), types.end(), typeId);
    }

    // Remove a type from the key.
    void remove(std::uint32_t typeId) {
        types.erase(
            std::remove(types.begin(), types.end(), typeId),
            types.end());
    }
};

struct ArchetypeKeyHash {
    std::size_t operator()(const ArchetypeKey& k) const {
        std::size_t h = 0;
        for (std::uint32_t t : k.types) {
            h = h * 31 + std::hash<std::uint32_t>{}(t);
        }
        return h;
    }
};

// ============================================================================
// ArchetypeChunk — fixed-capacity block within an archetype
// ============================================================================

constexpr std::size_t kMaxArchetypeComponents = 32;

class ArchetypeChunk {
public:
    explicit ArchetypeChunk(std::size_t capacity,
                            const std::vector<std::uint32_t>& typeIds)
        : capacity_(capacity), typeIds_(typeIds) {
        typeCount_ = std::min(typeIds_.size(), kMaxArchetypeComponents);
        for (std::size_t i = 0; i < typeCount_; ++i) {
            columns_[i].resize(capacity);
        }
    }

    std::size_t capacity() const { return capacity_; }
    std::size_t count() const { return count_; }
    bool full() const { return count_ >= capacity_; }
    bool empty() const { return count_ == 0; }

    const std::vector<std::uint32_t>& typeIds() const { return typeIds_; }
    std::size_t typeCount() const { return typeCount_; }

    int columnIndex(std::uint32_t typeId) const {
        for (std::size_t i = 0; i < typeCount_; ++i) {
            if (typeIds_[i] == typeId) return static_cast<int>(i);
        }
        return -1;
    }

    // Add an entity. Returns the local index within this chunk.
    std::size_t add(const std::vector<std::any>& data) {
        std::size_t idx = count_;
        for (std::size_t i = 0; i < typeCount_ && i < data.size(); ++i) {
            columns_[i][idx] = std::any(data[i]);
        }
        ++count_;
        return idx;
    }

    // Move-in: steal the any's content (leaves source in moved-from state).
    std::size_t moveIn(std::vector<std::any>& data) {
        std::size_t idx = count_;
        for (std::size_t i = 0; i < typeCount_ && i < data.size(); ++i) {
            columns_[i][idx] = std::move(data[i]);
        }
        ++count_;
        return idx;
    }

    // Remove entity at local index (swap-with-last for O(1) removal).
    void remove(std::size_t localIndex) {
        if (localIndex >= count_ || count_ == 0) return;
        std::size_t lastIdx = count_ - 1;
        if (localIndex != lastIdx) {
            for (std::size_t i = 0; i < typeCount_; ++i) {
                columns_[i][localIndex] = std::move(columns_[i][lastIdx]);
            }
        }
        --count_;
    }

    std::any& getRaw(std::size_t columnIdx, std::size_t localIndex) {
        if (columnIdx >= kMaxArchetypeComponents || localIndex >= count_) {
            static std::any empty;
            return empty;
        }
        return columns_[columnIdx][localIndex];
    }

    const std::any& getRaw(std::size_t columnIdx, std::size_t localIndex) const {
        if (columnIdx >= kMaxArchetypeComponents || localIndex >= count_) {
            static const std::any empty;
            return empty;
        }
        return columns_[columnIdx][localIndex];
    }

private:
    std::size_t capacity_;
    std::size_t count_ = 0;
    std::vector<std::uint32_t> typeIds_;
    std::size_t typeCount_ = 0;
    std::vector<std::any> columns_[kMaxArchetypeComponents];
};

// ============================================================================
// Archetype — a collection of chunks for one component signature
// ============================================================================

class Archetype {
public:
    Archetype(const ArchetypeKey& key, std::size_t chunkCapacity)
        : key_(key) {
        chunks_.emplace_back(chunkCapacity, key_.types);
    }

    const ArchetypeKey& key() const { return key_; }

    std::size_t entityCount() const {
        std::size_t total = 0;
        for (const auto& c : chunks_) total += c.count();
        return total;
    }

    std::size_t chunkCount() const { return chunks_.size(); }
    const std::vector<ArchetypeChunk>& chunks() const { return chunks_; }
    ArchetypeChunk& back() { return chunks_.back(); }

    // Entity handle storage — parallel to chunk data, stores the Entity
    // at each global index. Enables O(1) entity lookup and correct
    // index updates on swap-with-last removal.
    const std::vector<Entity>& entities() const { return entities_; }

    // Find chunk and local index for a global entity index.
    bool findEntity(std::size_t globalIndex, const ArchetypeChunk*& chunk,
                    std::size_t& localIndex) const {
        std::size_t remaining = globalIndex;
        for (const auto& c : chunks_) {
            if (remaining < c.count()) {
                chunk = &c;
                localIndex = remaining;
                return true;
            }
            remaining -= c.count();
        }
        return false;
    }

    // Add entity data. Returns the global index within this archetype.
    std::size_t addEntity(Entity entity, std::vector<std::any>&& data) {
        if (!chunks_.empty() && chunks_.back().full()) {
            chunks_.emplace_back(chunks_.back().capacity(), key_.types);
        }
        chunks_.back().moveIn(data);
        entities_.push_back(entity);
        return entities_.size() - 1;
    }

    // Remove entity at global index. Returns the entity handle of the
    // entity that was swapped into the removed position (or nullEntity).
    Entity removeEntity(std::size_t globalIndex) {
        const ArchetypeChunk* cchunk = nullptr;
        std::size_t localIdx = 0;
        if (!findEntity(globalIndex, cchunk, localIdx)) return nullEntity;
        auto* chunk = const_cast<ArchetypeChunk*>(cchunk);
        Entity removed = entities_[globalIndex];
        Entity swapped = entities_.back();
        chunk->remove(localIdx);
        entities_.pop_back();
        if (localIdx != chunk->count()) {
            entities_[localIdx] = swapped;
        }
        return swapped;
    }

    // Get raw component data by type ID and global index.
    std::any& getComponentRaw(std::uint32_t typeId, std::size_t globalIndex) {
        const ArchetypeChunk* cchunk = nullptr;
        std::size_t localIdx = 0;
        if (!findEntity(globalIndex, cchunk, localIdx)) {
            static std::any empty;
            return empty;
        }
        auto* chunk = const_cast<ArchetypeChunk*>(cchunk);
        int colIdx = chunk->columnIndex(typeId);
        if (colIdx < 0) {
            static std::any empty;
            return empty;
        }
        return chunk->getRaw(colIdx, localIdx);
    }

    const std::any& getComponentRaw(std::uint32_t typeId,
                                    std::size_t globalIndex) const {
        const ArchetypeChunk* chunk = nullptr;
        std::size_t localIdx = 0;
        if (!findEntity(globalIndex, chunk, localIdx)) {
            static const std::any empty;
            return empty;
        }
        int colIdx = chunk->columnIndex(typeId);
        if (colIdx < 0) {
            static const std::any empty;
            return empty;
        }
        return chunk->getRaw(colIdx, localIdx);
    }

    const std::vector<std::uint32_t>& typeIds() const { return key_.types; }

private:
    ArchetypeKey key_;
    std::vector<ArchetypeChunk> chunks_;
    std::vector<Entity> entities_;
};

// ============================================================================
// ArchetypeStore — archetype manager
// ============================================================================

class ArchetypeStore {
public:
    explicit ArchetypeStore(std::size_t chunkCapacity = 1024)
        : chunkCapacity_(chunkCapacity) {
        getArchetype(ArchetypeKey{});
    }

    // --- Entity management ---

    Entity createEntity() {
        Entity entity;
        if (!freeEntities_.empty()) {
            entity = freeEntities_.back();
            freeEntities_.pop_back();
            generations_[entity.index]++;
            entity.generation = generations_[entity.index];
            ++aliveCount_;
        } else {
            entity.index = static_cast<std::uint32_t>(generations_.size());
            generations_.push_back(0);
            generations_[entity.index]++;
            entity.generation = generations_[entity.index];
            ++aliveCount_;
        }

        ArchetypeKey emptyKey;
        Archetype* archetype = getArchetype(emptyKey);
        std::vector<std::any> data;
        std::size_t globalIdx = archetype->addEntity(entity, std::move(data));

        entityToArchetype_[entity] = emptyKey;
        entityToIndex_[entity] = globalIdx;
        return entity;
    }

    void destroyEntity(Entity entity) {
        if (!isAlive(entity)) return;

        auto archIt = entityToArchetype_.find(entity);
        if (archIt != entityToArchetype_.end()) {
            auto archetypeIt = archetypes_.find(archIt->second);
            if (archetypeIt != archetypes_.end()) {
                auto idxIt = entityToIndex_.find(entity);
                if (idxIt != entityToIndex_.end()) {
                    Entity swapped = archetypeIt->second->removeEntity(idxIt->second);
                    if (swapped.isValid()) {
                        entityToIndex_[swapped] = idxIt->second;
                    }
                }
            }
        }

        generations_[entity.index]++;
        entityToArchetype_.erase(entity);
        entityToIndex_.erase(entity);
        freeEntities_.push_back(Entity{entity.index,
            static_cast<std::uint32_t>(generations_[entity.index])});
        --aliveCount_;
    }

    void destroyAll() {
        for (std::size_t i = 0; i < generations_.size(); ++i) {
            generations_[i]++;
        }
        archetypes_.clear();
        entityToArchetype_.clear();
        entityToIndex_.clear();
        freeEntities_.clear();
        aliveCount_ = 0;
        getArchetype(ArchetypeKey{});
    }

    bool isAlive(Entity entity) const {
        return entity.index < generations_.size() &&
               generations_[entity.index] == entity.generation;
    }

    std::size_t aliveCount() const { return aliveCount_; }
    std::size_t entityCapacity() const { return generations_.size(); }
    std::size_t chunkCapacity() const { return chunkCapacity_; }

    // --- Component management ---

    template <typename T>
    T& addComponent(Entity entity, const T& value) {
        std::uint32_t typeId = ComponentTypeId<T>::value();

        // If already has this component, update it.
        if (hasComponent<T>(entity)) {
            return getComponent<T>(entity);
        }

        // Build new archetype key.
        ArchetypeKey newKey = getEntityKey(entity);
        newKey.add(typeId);

        // Move entity to the new archetype.
        moveToArchetype(entity, newKey);

        // Set the component value directly in the archetype's any.
        auto archIt = entityToArchetype_.find(entity);
        if (archIt == entityToArchetype_.end()) {
            static T fallback{};
            return fallback;
        }
        auto archetypeIt = archetypes_.find(archIt->second);
        if (archetypeIt == archetypes_.end()) {
            static T fallback{};
            return fallback;
        }
        auto idxIt = entityToIndex_.find(entity);
        if (idxIt == entityToIndex_.end()) {
            static T fallback{};
            return fallback;
        }
        Archetype* archetype = archetypeIt->second.get();
        archetype->getComponentRaw(typeId, idxIt->second) = value;
        return *std::any_cast<T>(&archetype->getComponentRaw(typeId, idxIt->second));
    }

    template <typename T>
    T& addComponent(Entity entity, T&& value) {
        return addComponent<T>(entity, static_cast<const T&>(value));
    }

    template <typename T>
    void removeComponent(Entity entity) {
        std::uint32_t typeId = ComponentTypeId<T>::value();
        if (!hasComponent<T>(entity)) return;

        ArchetypeKey newKey = getEntityKey(entity);
        newKey.remove(typeId);
        moveToArchetype(entity, newKey);
    }

    template <typename T>
    bool hasComponent(Entity entity) const {
        auto it = entityToArchetype_.find(entity);
        if (it == entityToArchetype_.end()) return false;
        return it->second.includes(ComponentTypeId<T>::value());
    }

    template <typename T>
    T& getComponent(Entity entity) {
        return *getComponentPtr<T>(entity);
    }

    template <typename T>
    const T& getComponent(Entity entity) const {
        return *getComponentPtr<T>(entity);
    }

    template <typename T>
    T* getComponentPtr(Entity entity) {
        std::uint32_t typeId = ComponentTypeId<T>::value();
        auto archIt = entityToArchetype_.find(entity);
        if (archIt == entityToArchetype_.end()) return nullptr;

        auto archetypeIt = archetypes_.find(archIt->second);
        if (archetypeIt == archetypes_.end()) return nullptr;

        auto idxIt = entityToIndex_.find(entity);
        if (idxIt == entityToIndex_.end()) return nullptr;

        Archetype* archetype = archetypeIt->second.get();
        std::any& raw = archetype->getComponentRaw(typeId, idxIt->second);
        if (!raw.has_value()) return nullptr;
        return std::any_cast<T>(&raw);
    }

    template <typename T>
    const T* getComponentPtr(Entity entity) const {
        return const_cast<ArchetypeStore*>(this)->getComponentPtr<T>(entity);
    }

    // Get the archetype key for an entity.
    ArchetypeKey getEntityKey(Entity entity) const {
        auto it = entityToArchetype_.find(entity);
        return it != entityToArchetype_.end() ? it->second : ArchetypeKey{};
    }

    // --- Archetype access ---

    std::size_t archetypeCount() const { return archetypes_.size(); }

    Archetype* getArchetype(const ArchetypeKey& key) {
        auto it = archetypes_.find(key);
        if (it != archetypes_.end()) {
            return it->second.get();
        }
        auto arch = std::make_unique<Archetype>(key, chunkCapacity_);
        Archetype* ptr = arch.get();
        archetypes_[key] = std::move(arch);
        return ptr;
    }

    // Get all entities in a specific archetype (by key).
    const std::vector<Entity>& entitiesInArchetype(const ArchetypeKey& key) {
        cachedEntities_.clear();
        auto it = archetypes_.find(key);
        if (it == archetypes_.end()) return cachedEntities_;

        for (const auto& [e, k] : entityToArchetype_) {
            if (k == key) {
                cachedEntities_.push_back(e);
            }
        }
        std::sort(cachedEntities_.begin(), cachedEntities_.end(),
                  [](const Entity& a, const Entity& b) {
                      return a.index < b.index;
                  });
        return cachedEntities_;
    }

    // --- EntityQuery: fast iteration ---

    // Query entities with ALL of the given component types.
    // Finds all archetypes that include ALL requested types (not just
    // exact matches), enabling "has component" queries across archetypes.
    // The callback receives (entity, component0&, component1&, ...).
    template <typename... Ts, typename Fn>
    void query(Fn&& fn) {
        ArchetypeKey queryKey;
        (queryKey.add(ComponentTypeId<Ts>::value()), ...);

        for (auto& [key, arch] : archetypes_) {
            // Check if this archetype includes all requested types.
            bool matches = true;
            for (std::uint32_t t : queryKey.types) {
                if (!key.includes(t)) {
                    matches = false;
                    break;
                }
            }
            if (!matches) continue;

            Archetype* archetype = arch.get();
            for (std::size_t g = 0; g < archetype->entityCount(); ++g) {
                Entity entity = findEntityAtIndex(key, g);
                if (!entity.isValid()) continue;
                callQuery<Ts...>(fn, entity, archetype, g);
            }
        }
    }

    // Iterate all entities (no filter).
    template <typename Fn>
    void forEach(Fn&& fn) {
        for (const auto& [key, arch] : archetypes_) {
            const auto& ents = arch->entities();
            for (const Entity& e : ents) {
                if (e.isValid()) {
                    fn(e);
                }
            }
        }
    }

    // Count entities with ALL of the given components.
    template <typename... Ts>
    std::size_t count() {
        ArchetypeKey queryKey;
        (queryKey.add(ComponentTypeId<Ts>::value()), ...);

        std::size_t total = 0;
        for (auto& [key, arch] : archetypes_) {
            bool matches = true;
            for (std::uint32_t t : queryKey.types) {
                if (!key.includes(t)) {
                    matches = false;
                    break;
                }
            }
            if (matches) {
                total += arch->entityCount();
            }
        }
        return total;
    }

    // --- EntityBuffer: deferred operations ---

    void beginBuffer() { bufferActive_ = true; }

    void deferDestroy(Entity entity) {
        if (bufferActive_) {
            pendingDestroys_.push_back(entity);
        } else {
            destroyEntity(entity);
        }
    }

    void deferCreate(std::function<void()> fn) {
        if (bufferActive_) {
            pendingCreates_.push_back(std::move(fn));
        } else {
            fn();
        }
    }

    void flushBuffer() {
        for (auto& fn : pendingCreates_) {
            fn();
        }
        pendingCreates_.clear();

        for (auto& e : pendingDestroys_) {
            destroyEntity(e);
        }
        pendingDestroys_.clear();

        bufferActive_ = false;
    }

    bool isBufferActive() const { return bufferActive_; }

private:
    // Move an entity from its current archetype to a new one.
    void moveToArchetype(Entity entity, const ArchetypeKey& newKey) {
        auto archIt = entityToArchetype_.find(entity);
        if (archIt == entityToArchetype_.end()) return;

        auto oldArchIt = archetypes_.find(archIt->second);
        if (oldArchIt == archetypes_.end()) return;

        auto idxIt = entityToIndex_.find(entity);
        if (idxIt == entityToIndex_.end()) return;

        Archetype* oldArchetype = oldArchIt->second.get();
        std::size_t oldIndex = idxIt->second;

        // Collect component data (moved) for types in the new key.
        std::vector<std::any> data;
        for (std::uint32_t typeId : newKey.types) {
            if (oldArchetype && oldArchetype->key().includes(typeId)) {
                std::any val = std::move(oldArchetype->getComponentRaw(typeId, oldIndex));
                data.push_back(std::move(val));
            } else {
                data.push_back(std::any());
            }
        }

        // Remove from old archetype.
        Entity swapped = oldArchetype->removeEntity(oldIndex);
        if (swapped.isValid()) {
            entityToIndex_[swapped] = oldIndex;
        }

        // Add to new archetype.
        Archetype* newArchetype = getArchetype(newKey);
        std::size_t newIndex = newArchetype->addEntity(entity, std::move(data));

        // Update mappings.
        entityToArchetype_[entity] = newKey;
        entityToIndex_[entity] = newIndex;
    }

    // Find an entity at a given global index within an archetype.
    Entity findEntityAtIndex(const ArchetypeKey& key, std::size_t globalIndex) {
        auto it = archetypes_.find(key);
        if (it == archetypes_.end()) return nullEntity;
        const auto& ents = it->second->entities();
        if (globalIndex >= ents.size()) return nullEntity;
        return ents[globalIndex];
    }

    template <typename... Ts, typename Fn>
    void callQuery(Fn& fn, Entity entity, Archetype* archetype,
                   std::size_t globalIndex) {
        // Build a tuple of component pointers and call fn with them.
        auto comps = std::make_tuple(
            std::any_cast<Ts>(&archetype->getComponentRaw(
                ComponentTypeId<Ts>::value(), globalIndex))...);
        callTuple(fn, entity, comps, std::index_sequence_for<Ts...>{});
    }

    template <typename Fn, typename... Ts, std::size_t... Is>
    void callTuple(Fn& fn, Entity entity,
                   std::tuple<Ts*...>& comps,
                   std::index_sequence<Is...>) {
        fn(entity, *std::get<Is>(comps)...);
    }

    std::size_t chunkCapacity_;
    std::vector<std::uint32_t> generations_;
    std::vector<Entity> freeEntities_;
    std::size_t aliveCount_ = 0;

    std::unordered_map<ArchetypeKey, std::unique_ptr<Archetype>, ArchetypeKeyHash>
        archetypes_;
    std::unordered_map<Entity, ArchetypeKey, EntityHash> entityToArchetype_;
    std::unordered_map<Entity, std::size_t, EntityHash> entityToIndex_;

    bool bufferActive_ = false;
    std::vector<Entity> pendingDestroys_;
    std::vector<std::function<void()>> pendingCreates_;

    mutable std::vector<Entity> cachedEntities_;
};

// ============================================================================
// EntityQuery — cached iteration handle
// ============================================================================

class EntityQuery {
public:
    EntityQuery() = default;

    // Initialize the query with a store and component type IDs.
    void init(ArchetypeStore* store, const std::vector<std::uint32_t>& typeIds) {
        store_ = store;
        typeIds_ = typeIds;
        ArchetypeKey key;
        for (std::uint32_t t : typeIds_) key.add(t);
        key_ = key;
    }

    // Get the archetype key for this query.
    const ArchetypeKey& key() const { return key_; }

    // Iterate matching entities. Callback receives (entity, component0&, ...).
    // This delegates to the store's templated query when used with
    // the query() method. For raw iteration, use the store's forEach.
    template <typename Fn>
    void each(Fn&& fn) {
        if (!store_) return;
        store_->forEach([&](Entity entity) {
            if (store_->getEntityKey(entity) == key_) {
                fn(entity);
            }
        });
    }

    // Count matching entities.
    std::size_t count() {
        if (!store_) return 0;
        auto it = store_->entitiesInArchetype(key_);
        return it.size();
    }

private:
    ArchetypeStore* store_ = nullptr;
    ArchetypeKey key_;
    std::vector<std::uint32_t> typeIds_;
};

} // namespace fm
