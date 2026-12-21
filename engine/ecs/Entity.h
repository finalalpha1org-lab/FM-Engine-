#pragma once
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

// FM Engine Entity Component System — core data types.
//
// Entity: a lightweight ID (slot index + generation). The generation
// makes stale references safe: when an entity is destroyed and its slot
// is recycled, the generation changes, so old handles no longer match.
//
// ComponentStorage<T>: flat, dense storage for one component type,
// kept cache-friendly for fast iteration over all components.

namespace fm {

struct Entity {
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    bool operator==(const Entity& other) const {
        return index == other.index && generation == other.generation;
    }
    bool operator!=(const Entity& other) const { return !(*this == other); }

    bool isValid() const { return index != 0 || generation != 0; }
};

// A null/invalid entity handle.
inline const Entity nullEntity{0, 0};

struct EntityHash {
    std::size_t operator()(const Entity& e) const {
        return std::hash<std::uint32_t>{}(e.index) ^
               (std::hash<std::uint32_t>{}(e.generation) << 1);
    }
};

// Generates and tracks entity IDs. Slots are recycled with an incremented
// generation, so destroyed-entity handles never alias a new entity.
class EntityManager {
public:
    Entity create() {
        if (!freeSlots_.empty()) {
            std::uint32_t index = freeSlots_.back();
            freeSlots_.pop_back();
            generations_[index]++;
            ++aliveCount_;
            return Entity{index, generations_[index]};
        }
        std::uint32_t index = static_cast<std::uint32_t>(generations_.size()) + 1;
        while (generations_.size() <= index) {
            generations_.push_back(0);
        }
        ++aliveCount_;
        return Entity{index, generations_[index]};
    }

    void destroy(const Entity& entity) {
        if (!isAlive(entity)) return;
        // Bump the generation so this handle is dead immediately (before the
        // slot is recycled). Without this, isAlive() would still return true
        // for a just-destroyed entity until the slot is reused.
        generations_[entity.index]++;
        freeSlots_.push_back(entity.index);
        --aliveCount_;
    }

    bool isAlive(const Entity& entity) const {
        return entity.index < generations_.size() &&
               generations_[entity.index] == entity.generation;
    }

    std::size_t aliveCount() const { return aliveCount_; }

private:
    std::vector<std::uint32_t> generations_;
    std::vector<std::uint32_t> freeSlots_;
    std::size_t aliveCount_ = 0;
};

// Flat, dense storage for one component type. Components are kept in a
// dense vector (swap-remove keeps it compact), with an entity -> slot
// map for lookups.
template <typename T>
class ComponentStorage {
public:
    // Adds (or replaces) the component for the given entity.
    void add(const Entity& entity, const T& component) {
        auto it = lookup_.find(entity);
        if (it != lookup_.end()) {
            components_[it->second] = component;
            return;
        }
        lookup_[entity] = components_.size();
        entities_.push_back(entity);
        components_.push_back(component);
    }

    // Removes the component for the given entity (keeps storage dense).
    void remove(const Entity& entity) {
        auto it = lookup_.find(entity);
        if (it == lookup_.end()) return;

        std::size_t slot = it->second;
        std::size_t last = components_.size() - 1;

        // Move the last element into the removed slot (swap-remove).
        if (slot != last) {
            components_[slot] = std::move(components_[last]);
            entities_[slot] = entities_[last];
            lookup_[entities_[slot]] = slot;
        }

        components_.pop_back();
        entities_.pop_back();
        lookup_.erase(it);
    }

    bool has(const Entity& entity) const {
        return lookup_.find(entity) != lookup_.end();
    }

    // Reference to the component for the entity (caller must check has()).
    T& get(const Entity& entity) {
        return components_[lookup_.at(entity)];
    }
    const T& get(const Entity& entity) const {
        return components_.at(lookup_.at(entity));
    }

    std::size_t size() const { return components_.size(); }

    // Removes all components. The caller is responsible for destroying
    // the associated entities first (e.g. via EntityManager::destroy).
    void clear() {
        components_.clear();
        entities_.clear();
        lookup_.clear();
    }

    // Iterates over all (entity, component) pairs (mutable components).
    template <typename Fn>
    void forEach(Fn&& fn) {
        for (std::size_t i = 0; i < components_.size(); ++i) {
            fn(entities_[i], components_[i]);
        }
    }

    // Iterates over all (entity, component) pairs (const components).
    template <typename Fn>
    void forEach(Fn&& fn) const {
        for (std::size_t i = 0; i < components_.size(); ++i) {
            fn(entities_[i], components_[i]);
        }
    }

private:
    std::vector<T> components_;
    std::vector<Entity> entities_;
    std::unordered_map<Entity, std::size_t, EntityHash> lookup_;
};

} // namespace fm
