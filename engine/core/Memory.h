#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// FM Engine core memory allocators.
//
// Both allocators hand out memory in large contiguous blocks and free
// everything at once on reset(). They are meant for short-lived,
// high-frequency allocations (per-frame scratch, ECS pools, ...),
// not for long-lived individual objects.

namespace fm {

// ============================ LinearAllocator ==============================
// Allocates from a single contiguous buffer with a "bump pointer".
// The fastest possible allocation: no per-block bookkeeping.
// All memory is released at once on reset().
class LinearAllocator {
public:
    static constexpr std::size_t defaultAlignment = alignof(std::max_align_t);

    LinearAllocator() = default;

    explicit LinearAllocator(std::size_t capacity) {
        reset(capacity);
    }

    // Restarts the allocator. If newCapacity is given (and different),
    // the buffer is resized; all previous pointers become invalid.
    void reset(std::size_t newCapacity = 0) {
        if (newCapacity != 0) {
            buffer_.resize(newCapacity);
        }
        offset_ = 0;
        used_ = 0;
    }

    // Allocates `size` bytes aligned to `alignment` (default alignment
    // is enough for any standard-layout object). Returns nullptr if the
    // buffer is full.
    void* allocate(std::size_t size, std::size_t alignment = defaultAlignment) {
        if (size == 0) return nullptr;
        // Alignment safety: reject non-power-of-two or zero alignment.
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) return nullptr;
        if (alignment > alignof(std::max_align_t) * 2) return nullptr;
        offset_ = alignUp(offset_, alignment);
        // Overflow guard: offset_ + size could wrap around.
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

// ============================ ArenaAllocator ================================
// Allocates from multiple fixed-size chunks. When the current chunk is
// full, a new chunk is added automatically. All chunks are released at
// once on reset().
class ArenaAllocator {
public:
    static constexpr std::size_t defaultAlignment = alignof(std::max_align_t);

    explicit ArenaAllocator(std::size_t chunkSize = 1024 * 1024)
        : chunkSize_(chunkSize) {}

    // Allocates `size` bytes aligned to `alignment`. Returns nullptr if
    // the allocation does not fit into a single chunk.
    void* allocate(std::size_t size, std::size_t alignment = defaultAlignment) {
        if (size == 0 || size > chunkSize_) return nullptr;
        // Alignment safety: reject non-power-of-two or zero alignment.
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) return nullptr;
        if (alignment > alignof(std::max_align_t) * 2) return nullptr;

        if (chunks_.empty()) {
            addChunk();
        }

        std::size_t offset = alignUp(chunks_.back().offset, alignment);
        // Overflow guard: offset + size could wrap around.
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

    // Frees all chunks at once. All previous pointers become invalid.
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

} // namespace fm
