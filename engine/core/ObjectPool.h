// ============================================================================
// FM Engine — Core: Object Pool System (Step 27p)
// ----------------------------------------------------------------------------
// A typed object pool that constructs objects up front, reuses them
// on acquire/release, and avoids per-object allocation at runtime.
// Ideal for high-frequency, short-lived objects: particles, bullets,
// game entities, physics events.
//
//   ObjectPool<T>     — typed pool with free-list reuse
//   ObjectPoolStats  — allocation statistics
//
// The pool calls the default constructor on acquire for newly created
// objects and the destructor on explicit destruction. Objects in the
// free list are NOT destroyed — they stay constructed for reuse.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <cstddef>
#include <algorithm>
#include <new>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace fm {

// ============================================================================
// ObjectPoolStats — allocation statistics
// ============================================================================

struct ObjectPoolStats {
    std::size_t totalCreated = 0;     // total objects ever constructed
    std::size_t peakLive = 0;         // highest number of simultaneously live objects
    std::size_t liveCount = 0;        // currently acquired objects
    std::size_t freeCount = 0;        // objects in the free list
    std::size_t poolCapacity = 0;     // total capacity (live + free)
};

// ============================================================================
// ObjectPool<T> — typed object pool
// ============================================================================

// A thread-safe object pool for type T. Objects are constructed on
// acquire (if not in the free list), and returned to the pool on
// release. The pool manages a free-list of constructed objects for
// reuse, eliminating per-frame allocation.
template <typename T>
class ObjectPool {
public:
    // Constructs a pool that creates objects with the default constructor.
    ObjectPool() = default;

    // Constructs a pool that creates objects using the given factory.
    explicit ObjectPool(std::function<T()> factory)
        : factory_(std::move(factory)) {}

    // Sets or replaces the factory function for creating new objects.
    void setFactory(std::function<T()> factory) {
        factory_ = std::move(factory);
    }

    // ---- Acquire / Release ----

    // Acquires an object from the pool. If the free list is empty,
    // a new object is constructed (using the factory or default
    // constructor). Returns a pointer to the object. The caller must
    // call release() to return it.
    //
    // If the pool has a max capacity and it's been reached, returns
    // nullptr.
    T* acquire() {
        std::lock_guard<std::mutex> lock(mutex_);

        // Try to reuse from the free list.
        if (!freeList_.empty()) {
            T* obj = freeList_.back();
            freeList_.pop_back();
            ++stats_.liveCount;
            updatePeak();
            return obj;
        }

        // Allocate a new object if capacity allows.
        if (maxCapacity_ > 0 && stats_.liveCount + stats_.freeCount >= maxCapacity_) {
            return nullptr;  // at capacity
        }

        T* obj = construct();
        freeStore_.push_back(obj);
        ++stats_.totalCreated;
        ++stats_.liveCount;
        updatePeak();
        return obj;
    }

    // Returns an object to the pool for reuse. The object must have
    // been previously acquired via acquire().
    void release(T* obj) {
        if (obj == nullptr) return;
        std::lock_guard<std::mutex> lock(mutex_);

        if (stats_.liveCount > 0) --stats_.liveCount;
        freeList_.push_back(obj);
        ++stats_.freeCount;
    }

    // Returns multiple objects to the pool.
    void release(T* obj, std::size_t count) {
        if (obj == nullptr || count == 0) return;
        std::lock_guard<std::mutex> lock(mutex_);

        if (stats_.liveCount >= count) stats_.liveCount -= count;
        for (std::size_t i = 0; i < count; ++i) {
            freeList_.push_back(obj + i);
        }
        stats_.freeCount = freeList_.size();
    }

    // ---- RAII guard ----

    // An RAII guard that automatically returns the object to the pool
    // when destroyed. Useful for scope-bound object ownership.
    class PoolGuard {
    public:
        PoolGuard(ObjectPool& pool, T* obj) : pool_(pool), obj_(obj) {}
        ~PoolGuard() { pool_.release(obj_); }

        // Prevent copying.
        PoolGuard(const PoolGuard&) = delete;
        PoolGuard& operator=(const PoolGuard&) = delete;

        T* get() const { return obj_; }
        T* operator->() const { return obj_; }
        T& operator*() const { return *obj_; }

        // Releases the object early.
        void release() {
            if (obj_ != nullptr) {
                pool_.release(obj_);
                obj_ = nullptr;
            }
        }

    private:
        ObjectPool& pool_;
        T* obj_;
    };

    // Acquires an object and returns a PoolGuard for automatic release.
    PoolGuard acquireGuard() {
        T* obj = acquire();
        return PoolGuard(*this, obj);
    }

    // ---- Capacity ----

    // Sets the maximum number of objects the pool will create. If
    // maxCapacity is 0, the pool is unlimited.
    void setMaxCapacity(std::size_t maxCapacity) {
        std::lock_guard<std::mutex> lock(mutex_);
        maxCapacity_ = maxCapacity;
    }

    std::size_t maxCapacity() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return maxCapacity_;
    }

    // ---- Stats ----

    ObjectPoolStats getStats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return stats_;
    }

    // ---- Clear ----

    // Destroys all objects in the free list and clears it. Live objects
    // (acquired but not yet released) are NOT affected.
    void clearFreeList() {
        std::lock_guard<std::mutex> lock(mutex_);
        // Remove freed objects from the store as well.
        freeStore_.erase(
            std::remove_if(freeStore_.begin(), freeStore_.end(),
                           [&](T* o) {
                               for (T* f : freeList_) {
                                   if (f == o) return true;
                               }
                               return false;
                           }),
            freeStore_.end());
        for (T* obj : freeList_) {
            destroy(obj);
        }
        freeList_.clear();
        stats_.freeCount = 0;
        stats_.poolCapacity = freeStore_.size();
    }

    // ---- Destroy all ----

    // Destroys ALL objects in the pool, both free and live. This is
    // dangerous if objects are still in use — call only when the pool
    // is no longer needed.
    void destroyAll() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (T* obj : freeStore_) {
            destroy(obj);
        }
        freeStore_.clear();
        freeList_.clear();
        stats_.totalCreated = 0;
        stats_.liveCount = 0;
        stats_.freeCount = 0;
        stats_.peakLive = 0;
        stats_.poolCapacity = 0;
    }

    // ---- Destructor ----

    ~ObjectPool() {
        destroyAll();
    }

    // Non-copyable, non-movable (contains mutex).
    ObjectPool(const ObjectPool&) = delete;
    ObjectPool& operator=(const ObjectPool&) = delete;

private:
    mutable std::mutex mutex_;
    std::vector<T*> freeStore_;    // all allocated objects
    std::vector<T*> freeList_;     // available for reuse
    std::function<T()> factory_;
    std::size_t maxCapacity_ = 0;  // 0 = unlimited
    ObjectPoolStats stats_;

    T* construct() {
        if (factory_) {
            T* obj = new T(factory_());
            return obj;
        }
        T* obj = new T();
        return obj;
    }

    void destroy(T* obj) {
        delete obj;
    }

    void updatePeak() {
        if (stats_.liveCount > stats_.peakLive) {
            stats_.peakLive = stats_.liveCount;
        }
        stats_.freeCount = freeList_.size();
        stats_.poolCapacity = freeStore_.size();
    }
};

// ============================================================================
// ObjectPool2 — pool with initial pre-allocation
// ============================================================================

// Like ObjectPool<T> but pre-allocates a number of objects at
// construction. Useful when the expected count is known upfront.
template <typename T>
class ObjectPool2 {
public:
    // Pre-allocates `initialSize` objects.
    explicit ObjectPool2(std::size_t initialSize = 0) {
        if (initialSize > 0) {
            reserve(initialSize);
        }
    }

    // Pre-allocates `count` objects.
    void reserve(std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            T* obj = new T();
            if (obj) {
                freeStore_.push_back(obj);
                freeList_.push_back(obj);
                ++stats_.totalCreated;
                ++stats_.freeCount;
                stats_.poolCapacity = freeStore_.size();
            }
        }
    }

    T* acquire() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!freeList_.empty()) {
            T* obj = freeList_.back();
            freeList_.pop_back();
            ++stats_.liveCount;
            if (stats_.liveCount > stats_.peakLive)
                stats_.peakLive = stats_.liveCount;
            --stats_.freeCount;
            return obj;
        }

        if (maxCapacity_ > 0 && stats_.liveCount + stats_.freeCount >= maxCapacity_) {
            return nullptr;
        }

        T* obj = new T();
        freeStore_.push_back(obj);
        ++stats_.totalCreated;
        ++stats_.liveCount;
        if (stats_.liveCount > stats_.peakLive)
            stats_.peakLive = stats_.liveCount;
        stats_.poolCapacity = freeStore_.size();
        return obj;
    }

    void release(T* obj) {
        if (obj == nullptr) return;
        std::lock_guard<std::mutex> lock(mutex_);
        if (stats_.liveCount > 0) --stats_.liveCount;
        freeList_.push_back(obj);
        ++stats_.freeCount;
    }

    ObjectPoolStats getStats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return stats_;
    }

    void setMaxCapacity(std::size_t max) {
        std::lock_guard<std::mutex> lock(mutex_);
        maxCapacity_ = max;
    }

    void clearFreeList() {
        std::lock_guard<std::mutex> lock(mutex_);
        freeStore_.erase(
            std::remove_if(freeStore_.begin(), freeStore_.end(),
                           [&](T* o) {
                               for (T* f : freeList_) {
                                   if (f == o) return true;
                               }
                               return false;
                           }),
            freeStore_.end());
        for (T* obj : freeList_) {
            delete obj;
        }
        freeList_.clear();
        stats_.freeCount = 0;
        stats_.poolCapacity = freeStore_.size();
    }

    void destroyAll() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (T* obj : freeStore_) {
            delete obj;
        }
        freeStore_.clear();
        freeList_.clear();
        stats_ = ObjectPoolStats{};
    }

    ~ObjectPool2() { destroyAll(); }

    ObjectPool2(const ObjectPool2&) = delete;
    ObjectPool2& operator=(const ObjectPool2&) = delete;

private:
    mutable std::mutex mutex_;
    std::vector<T*> freeStore_;
    std::vector<T*> freeList_;
    std::size_t maxCapacity_ = 0;
    ObjectPoolStats stats_;
};

} // namespace fm
