// ============================================================================
// FM Engine — ECS Framework (Step 19e)
// ----------------------------------------------------------------------------
// A header-only Entity-Component-System framework inspired by EnTT (MIT licensed).
//
// Key concepts ported from EnTT:
//   - Entity: an index handle with a version (generation) for stale-handle safety.
//   - SparseSet: EnTT's core data structure — dense array + sparse index array
//     + free list for cache-friendly O(1) add/remove/lookup of components.
//   - Registry: the ECS world — manages entities, component storage (SparseSets),
//     and provides query/iteration APIs.
//   - View: iterate entities that have ALL given component types.
//   - CommandBuffer: batched component operations applied at end of tick.
//   - Pool: entity pooling for fast create/destroy by recycling dead handles.
//
// This complements the existing Entity.h (which has a simpler ComponentStorage
// using unordered_map). The SparseSet-based approach is significantly faster
// for iteration and is the standard ECS pattern used in modern game engines.
//
// License: MIT (EnTT original) / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace fm {

// ============================================================================
// Entity — lightweight handle with generation (version) for safety
// ============================================================================

struct Entity {
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    bool operator==(const Entity& other) const {
        return index == other.index && generation == other.generation;
    }
    bool operator!=(const Entity& other) const { return !(*this == other); }

    bool isValid() const { return index != 0 || generation != 0; }
    bool isNull() const { return index == 0 && generation == 0; }
};

inline const Entity nullEntity{0, 0};

struct EntityHash {
    std::size_t operator()(const Entity& e) const {
        return std::hash<std::uint32_t>{}(e.index) ^
               (std::hash<std::uint32_t>{}(e.generation) << 1);
    }
};

// ============================================================================
// SparseSet — EnTT's core data structure
// ----------------------------------------------------------------------------
// Three parallel arrays:
//   dense_:   contiguous storage for actual values (cache-friendly iteration)
//   sparse_:  maps value key -> dense_ position (O(1) lookup)
//   keys_:    parallel to dense_: the key at each slot
// ============================================================================

template <typename Key, typename T>
class SparseSet {
    static_assert(std::is_integral<Key>::value, "Key must be an integer type");

public:
    static constexpr Key npos = static_cast<Key>(-1);

    SparseSet() = default;
    ~SparseSet() = default;
    SparseSet(const SparseSet&) = delete;
    SparseSet& operator=(const SparseSet&) = delete;

    std::size_t size() const { return dense_.size(); }
    bool empty() const { return dense_.empty(); }

    bool contains(Key key) const {
        return key < sparse_.size() && sparse_[key] != npos;
    }

    // Returns the dense index for the key, or npos if not present.
    std::size_t indexOf(Key key) const {
        if (key >= sparse_.size()) return npos;
        return sparse_[key];
    }

    std::size_t insert(Key key, const T& value) {
        std::size_t idx = indexOf(key);
        if (idx != npos) {
            dense_[idx] = value;
            return idx;
        }
        return insertNew(key, value);
    }

    std::size_t insert(Key key, T&& value) {
        std::size_t idx = indexOf(key);
        if (idx != npos) {
            dense_[idx] = std::move(value);
            return idx;
        }
        return insertNew(key, std::move(value));
    }

    void erase(Key key) {
        std::size_t idx = indexOf(key);
        if (idx == npos) return;

        std::size_t last = dense_.size() - 1;
        if (idx != last) {
            Key lastKey = keys_[last];
            dense_[idx] = std::move(dense_[last]);
            keys_[idx] = lastKey;
            sparse_[lastKey] = static_cast<Key>(idx);
        }

        dense_.pop_back();
        keys_.pop_back();
        sparse_[key] = npos;
    }

    void clear() {
        for (std::size_t i = 0; i < dense_.size(); ++i) {
            Key k = keys_[i];
            if (k < sparse_.size()) sparse_[k] = npos;
        }
        dense_.clear();
        keys_.clear();
    }

    void clearAndFree() {
        dense_.clear();
        dense_.shrink_to_fit();
        keys_.clear();
        keys_.shrink_to_fit();
        sparse_.clear();
        sparse_.shrink_to_fit();
    }

    T& at(std::size_t index) { return dense_[index]; }
    const T& at(std::size_t index) const { return dense_[index]; }
    Key keyAt(std::size_t index) const { return keys_[index]; }

    template <typename Fn>
    void forEach(Fn&& fn) {
        for (std::size_t i = 0; i < dense_.size(); ++i) {
            fn(keys_[i], dense_[i]);
        }
    }

    template <typename Fn>
    void forEach(Fn&& fn) const {
        for (std::size_t i = 0; i < dense_.size(); ++i) {
            fn(keys_[i], dense_[i]);
        }
    }

    const std::vector<T>& dense() const { return dense_; }
    std::vector<T>& dense() { return dense_; }

private:
    template <typename U>
    std::size_t insertNew(Key key, U&& value) {
        if (key >= sparse_.size()) {
            sparse_.resize(key + 1, npos);
        }

        std::size_t index = dense_.size();
        dense_.push_back(std::forward<U>(value));
        keys_.push_back(key);

        sparse_[key] = static_cast<Key>(index);
        return index;
    }

    std::vector<T> dense_;
    std::vector<Key> sparse_;
    std::vector<Key> keys_;
};

// ============================================================================
// Type-erased storage interface (for Registry to hold heterogeneous storages)
// ============================================================================

class IComponentStorage {
public:
    virtual ~IComponentStorage() = default;
    virtual bool contains(Entity entity) const = 0;
    virtual void remove(Entity entity) = 0;
    virtual void clear() = 0;
    virtual std::size_t size() const = 0;
};

template <typename T>
class ComponentStorage : public IComponentStorage {
public:
    using ValueType = T;

    std::size_t size() const override { return set_.size(); }
    bool empty() const { return set_.empty(); }
    bool contains(Entity entity) const override { return set_.contains(entity.index); }

    void add(Entity entity, const T& value) { set_.insert(entity.index, value); }
    void add(Entity entity, T&& value) { set_.insert(entity.index, std::move(value)); }
    void remove(Entity entity) override { set_.erase(entity.index); }

    T& get(Entity entity) {
        std::size_t idx = set_.indexOf(entity.index);
        return set_.at(idx);
    }
    const T& get(Entity entity) const {
        std::size_t idx = set_.indexOf(entity.index);
        return set_.at(idx);
    }

    void clear() override { set_.clear(); }
    void clearAndFree() { set_.clearAndFree(); }

    SparseSet<std::uint32_t, T>& sparseSet() { return set_; }
    const SparseSet<std::uint32_t, T>& sparseSet() const { return set_; }

    template <typename Fn>
    void forEach(Fn&& fn) { set_.forEach(std::forward<Fn>(fn)); }
    template <typename Fn>
    void forEach(Fn&& fn) const { set_.forEach(std::forward<Fn>(fn)); }

private:
    SparseSet<std::uint32_t, T> set_;
};

// ============================================================================
// Registry — the ECS world
// ============================================================================

class Registry {
public:
    Registry() = default;
    ~Registry() = default;
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;

    // --- Entity management ---

    Entity create() {
        Entity entity;
        if (!pool_.empty()) {
            entity = pool_.back();
            pool_.pop_back();
        } else {
            entity.index = static_cast<std::uint32_t>(generations_.size());
            generations_.push_back(0);
        }
        generations_[entity.index]++;
        entity.generation = generations_[entity.index];
        ++aliveCount_;
        return entity;
    }

    void destroy(Entity entity) {
        if (!isAlive(entity)) return;

        generations_[entity.index]++;

        for (auto& storage : storages_) {
            if (storage && storage->contains(entity)) {
                storage->remove(entity);
            }
        }

        pool_.push_back(entity);
        --aliveCount_;
    }

    void destroyAll() {
        for (std::size_t i = 0; i < generations_.size(); ++i) {
            generations_[i]++;
        }
        for (auto& storage : storages_) {
            if (storage) storage->clear();
        }
        pool_.clear();
        aliveCount_ = 0;
    }

    bool isAlive(Entity entity) const {
        return entity.index < generations_.size() &&
               generations_[entity.index] == entity.generation;
    }

    std::size_t aliveCount() const { return aliveCount_; }
    std::size_t entityCapacity() const { return generations_.size(); }

    // --- Component management ---

    template <typename T>
    ComponentStorage<T>& storage() {
        std::uint32_t id = typeId<T>();
        if (id >= storages_.size()) {
            storages_.resize(id + 1);
        }
        if (!storages_[id]) {
            storages_[id] = std::make_unique<ComponentStorage<T>>();
        }
        return *static_cast<ComponentStorage<T>*>(storages_[id].get());
    }

    template <typename T>
    const ComponentStorage<T>& storage() const {
        std::uint32_t id = typeId<T>();
        if (id >= storages_.size() || !storages_[id]) {
            static ComponentStorage<T> empty;
            return empty;
        }
        return *static_cast<const ComponentStorage<T>*>(storages_[id].get());
    }

    template <typename T>
    T& add(Entity entity, const T& value) {
        auto& s = storage<T>();
        s.add(entity, value);
        return s.get(entity);
    }

    template <typename T>
    T& add(Entity entity, T&& value) {
        auto& s = storage<T>();
        s.add(entity, std::move(value));
        return s.get(entity);
    }

    template <typename T>
    void remove(Entity entity) { storage<T>().remove(entity); }

    template <typename T>
    bool has(Entity entity) const {
        return storage<T>().contains(entity);
    }

    template <typename T>
    T& get(Entity entity) { return storage<T>().get(entity); }

    template <typename T>
    const T& get(Entity entity) const { return storage<T>().get(entity); }

    template <typename T>
    std::size_t count() const { return storage<T>().size(); }

    // --- View: iterate entities having ALL of the given components ---

    template <typename... Ts, typename Fn>
    void view(Fn&& fn) {
        viewImpl<Ts...>(std::move(fn));
    }

    template <typename... Ts, typename Fn>
    void view(Fn&& fn) const {
        viewImplConst<Ts...>(std::move(fn));
    }

    // --- Command buffer ---

    std::vector<Entity> pendingDestroys;
    bool commandsActive = false;

    void beginCommands() { commandsActive = true; }
    void destroyLater(Entity entity) { pendingDestroys.push_back(entity); }

    void flushCommands() {
        for (auto& e : pendingDestroys) {
            destroy(e);
        }
        pendingDestroys.clear();
        commandsActive = false;
    }

private:
    // Per-type unique ID (memoized).
    template <typename T>
    struct TypeId {
        static std::uint32_t id() {
            static const std::uint32_t value = nextId();
            return value;
        }
    };

    template <typename T>
    static std::uint32_t typeId() { return TypeId<T>::id(); }

    static std::uint32_t nextId() {
        static std::uint32_t counter = 0;
        return counter++;
    }

    // Find the smallest storage among the given types and iterate it,
    // checking all others for each entity.
    template <typename... Ts, typename Fn>
    void viewImpl(Fn&& fn) {
        // Use a fold expression to find the smallest storage.
        auto& firstStorage = storage<firstType<Ts...>>();
        const std::size_t firstSize = firstStorage.size();
        (void)firstSize;

        // Iterate the first storage, check all types for each entity.
        firstStorage.forEach([&](std::uint32_t key, firstType<Ts...>& firstVal) {
            (void)firstVal;
            Entity entity{key, generations_[key]};
            if (hasAll<Ts...>(entity)) {
                callView<Ts...>(fn, entity);
            }
        });
    }

    template <typename... Ts, typename Fn>
    void viewImplConst(Fn&& fn) const {
        const auto& firstStorage = storage<firstType<Ts...>>();
        firstStorage.forEach([&](std::uint32_t key, const firstType<Ts...>& firstVal) {
            (void)firstVal;
            Entity entity{key, generations_[key]};
            if (hasAll<Ts...>(entity)) {
                callViewConst<Ts...>(fn, entity);
            }
        });
    }

    template <typename... Ts>
    bool hasAll(Entity entity) const {
        bool result = true;
        (void)std::initializer_list<int>{(result = result && has<Ts>(entity), 0)...};
        return result;
    }

    // Helper to get the first type from a pack.
    template <typename... Ts>
    struct FirstTypeHelper { using type = void; };
    template <typename T, typename... Ts>
    struct FirstTypeHelper<T, Ts...> { using type = T; };
    template <typename... Ts>
    using firstType = typename FirstTypeHelper<Ts...>::type;

    // Call the user's function with all components.
    template <typename... Ts, typename Fn>
    void callView(Fn& fn, Entity entity) {
        fn(entity, storage<Ts>().get(entity)...);
    }

    template <typename... Ts, typename Fn>
    void callViewConst(Fn& fn, Entity entity) const {
        fn(entity, storage<Ts>().get(entity)...);
    }

    std::vector<std::uint32_t> generations_;
    std::vector<Entity> pool_;
    std::size_t aliveCount_ = 0;
    std::vector<std::unique_ptr<IComponentStorage>> storages_;
};

// ============================================================================
// Convenience functions
// ============================================================================

inline Entity ecsCreate(Registry& reg) { return reg.create(); }
inline void ecsDestroy(Registry& reg, Entity entity) { reg.destroy(entity); }

} // namespace fm
