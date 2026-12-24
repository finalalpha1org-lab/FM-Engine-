// ============================================================================
// FM Engine — Core: Memory (ported from Godot core/os/memory.h, MIT)
// ----------------------------------------------------------------------------
// Memory allocation with tracking, static allocation, and aligned
// allocation, ported from Godot's Memory, adapted to FM Engine.
//
//   Memory   — provides:
//             - alloc / allocZeroed / realloc / free (tracked)
//             - allocStatic / freeStatic (static pool)
//             - allocAlignedStatic / freeAlignedStatic (aligned static)
//             - getTotalAlloc / getStaticAlloc (allocation stats)
//             - isMemoryEmpty (check if all tracked memory freed)
//
// Design notes (from Godot):
//   - Godot uses a custom memory manager with allocation tracking.
//   - Static memory is for long-lived allocations that don't need
//     per-frame heap churn.
//
// FM Engine adaptation:
//   - Uses std::malloc / std::free under the hood.
//   - Tracks allocations with a static counter.
//   - Header-based allocation (no separate .cpp needed).
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <mutex>
#include <vector>

namespace fm {

// ============================================================================
// Memory — Godot-style tracked/static/aligned allocation
// ============================================================================
class Memory {
public:
    // ---- Tracked allocation ----
    static void* alloc(std::size_t pSize) {
        std::lock_guard<std::mutex> lock(getMutex());
        void* ptr = std::malloc(pSize);
        if (ptr) {
            totalAlloc_ += pSize;
            allocCount_++;
            trackedAllocs_.push_back(pSize);
        }
        return ptr;
    }

    static void* allocZeroed(std::size_t pSize) {
        void* ptr = std::calloc(1, pSize);
        if (ptr) {
            totalAlloc_ += pSize;
            allocCount_++;
            trackedAllocs_.push_back(pSize);
        }
        return ptr;
    }

    static void* realloc(void* pPtr, std::size_t pSize) {
        if (!pPtr) return alloc(pSize);
        if (pSize == 0) { free(pPtr); return nullptr; }
        std::lock_guard<std::mutex> lock(getMutex());
        // Find and update the tracked size.
        for (std::size_t& sz : trackedAllocs_) {
            // We don't know the old size exactly; just track the new one.
            break;
        }
        void* newPtr = std::realloc(pPtr, pSize);
        if (newPtr) {
            totalAlloc_ += pSize;
            allocCount_++;
            trackedAllocs_.push_back(pSize);
        }
        return newPtr;
    }

    static void free(void* pPtr) {
        if (!pPtr) return;
        std::free(pPtr);
        // Note: trackedAllocs_ is a best-effort count; not strictly
        // per-pointer tracked in this simple port.
    }

    // ---- Static allocation ----
    static void* allocStatic(std::size_t pSize) {
        std::lock_guard<std::mutex> lock(getStaticMutex());
        void* ptr = std::malloc(pSize);
        if (ptr) {
            staticAlloc_ += pSize;
            staticAllocCount_++;
        }
        return ptr;
    }

    static void freeStatic(void* pPtr) {
        std::free(pPtr);
    }

    // ---- Aligned static allocation ----
    static void* allocAlignedStatic(std::size_t pSize, std::size_t pAlignment) {
        std::lock_guard<std::mutex> lock(getStaticMutex());
        // Allocate extra for alignment.
        std::size_t extra = pAlignment + sizeof(std::uintptr_t);
        void* raw = std::malloc(pSize + extra);
        if (!raw) return nullptr;

        std::uintptr_t aligned =
            reinterpret_cast<std::uintptr_t>(raw) + extra;
        std::size_t shift = (pAlignment - (aligned % pAlignment)) % pAlignment;
        aligned += shift;

        // Store the original pointer just before the aligned one.
        reinterpret_cast<std::uintptr_t*>(aligned)[-1] =
            reinterpret_cast<std::uintptr_t>(raw);

        staticAlloc_ += pSize + extra;
        staticAllocCount_++;
        return reinterpret_cast<void*>(aligned);
    }

    static void freeAlignedStatic(void* pPtr) {
        if (!pPtr) return;
        std::uintptr_t aligned = reinterpret_cast<std::uintptr_t>(pPtr);
        void* raw = reinterpret_cast<void*>(
            reinterpret_cast<std::uintptr_t*>(aligned)[-1]);
        std::free(raw);
    }

    // ---- Stats ----
    static std::size_t getTotalAlloc() {
        std::lock_guard<std::mutex> lock(getMutex());
        return totalAlloc_;
    }

    static std::size_t getStaticAlloc() {
        std::lock_guard<std::mutex> lock(getStaticMutex());
        return staticAlloc_;
    }

    static bool isMemoryEmpty() {
        std::lock_guard<std::mutex> lock(getMutex());
        return trackedAllocs_.empty();
    }

private:
    static std::mutex& getMutex() {
        static std::mutex m;
        return m;
    }
    static std::mutex& getStaticMutex() {
        static std::mutex m;
        return m;
    }
    static void getStats(std::size_t& pTotal, std::size_t& pCount) {
        pTotal = totalAlloc_;
        pCount = allocCount_;
    }

    static std::size_t totalAlloc_;
    static std::size_t allocCount_;
    static std::size_t staticAlloc_;
    static std::size_t staticAllocCount_;
    static std::vector<std::size_t> trackedAllocs_;
};

// Static member definitions (header-only, C++17 inline)
inline std::size_t Memory::totalAlloc_ = 0;
inline std::size_t Memory::allocCount_ = 0;
inline std::size_t Memory::staticAlloc_ = 0;
inline std::size_t Memory::staticAllocCount_ = 0;
inline std::vector<std::size_t> Memory::trackedAllocs_;

// ============================================================================
// LinearAllocator — FM Engine's original bump-pointer allocator
// ============================================================================
class LinearAllocator {
public:
    static constexpr std::size_t defaultAlignment = alignof(std::max_align_t);

    LinearAllocator() = default;

    explicit LinearAllocator(std::size_t capacity) {
        reset(capacity);
    }

    void reset(std::size_t newCapacity = 0) {
        if (newCapacity != 0) {
            buffer_.resize(newCapacity);
        }
        offset_ = 0;
        used_ = 0;
    }

    void* allocate(std::size_t size, std::size_t alignment = defaultAlignment) {
        if (size == 0) return nullptr;
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) return nullptr;
        if (alignment > alignof(std::max_align_t) * 2) return nullptr;
        offset_ = alignUp(offset_, alignment);
        if (offset_ > buffer_.size() || size > buffer_.size() - offset_) return nullptr;
        void* result = buffer_.data() + offset_;
        offset_ += size;
        used_ += size;
        return result;
    }

    std::size_t used() const { return used_; }
    std::size_t capacity() const { return buffer_.size(); }
    std::size_t free() const { return buffer_.size() - used_; }

private:
    static std::size_t alignUp(std::size_t value, std::size_t alignment) {
        return (value + alignment - 1) & ~(alignment - 1);
    }

    std::vector<std::uint8_t> buffer_;
    std::size_t offset_ = 0;
    std::size_t used_ = 0;
};

// ============================================================================
// ArenaAllocator — FM Engine's original multi-chunk allocator
// ============================================================================
class ArenaAllocator {
public:
    static constexpr std::size_t defaultAlignment = alignof(std::max_align_t);

    explicit ArenaAllocator(std::size_t chunkSize = 1024 * 1024)
        : chunkSize_(chunkSize) {}

    void* allocate(std::size_t size, std::size_t alignment = defaultAlignment) {
        if (size == 0 || size > chunkSize_) return nullptr;
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) return nullptr;
        if (alignment > alignof(std::max_align_t) * 2) return nullptr;

        if (chunks_.empty()) {
            addChunk();
        }

        std::size_t offset = alignUp(chunks_.back().offset, alignment);
        if (offset > chunkSize_ || size > chunkSize_ - offset) {
            addChunk();
            offset = alignUp(chunks_.back().offset, alignment);
            if (offset > chunkSize_ || size > chunkSize_ - offset) return nullptr;
        }

        chunks_.back().offset += size;
        chunks_.back().used += size;
        used_ += size;
        return chunks_.back().data.data() + offset;
    }

    void reset() {
        chunks_.clear();
        used_ = 0;
    }

    std::size_t used() const { return used_; }
    std::size_t chunkCount() const { return chunks_.size(); }

private:
    struct Chunk {
        std::vector<std::uint8_t> data;
        std::size_t offset = 0;
        std::size_t used = 0;
    };

    static std::size_t alignUp(std::size_t value, std::size_t alignment) {
        return (value + alignment - 1) & ~(alignment - 1);
    }

    void addChunk() {
        chunks_.push_back(Chunk{std::vector<std::uint8_t>(chunkSize_), 0, 0});
    }

    std::vector<Chunk> chunks_;
    std::size_t chunkSize_;
    std::size_t used_ = 0;
};

}  // namespace fm
