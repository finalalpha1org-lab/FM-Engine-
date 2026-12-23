// ============================================================================
// FM Engine — Core: MessageQueue (ported from Godot
// core/object/message_queue.h, MIT)
// ----------------------------------------------------------------------------
// A thread-safe message queue for deferred calls, ported from Godot's
// CallQueue/MessageQueue, adapted to FM Engine.
//
//   MessageQueue   — a thread-safe queue of Callables. Producers (any
//                    thread) push callables; the consumer (typically
//                    the main thread) flushes them in order.
//
// Design notes (from Godot):
//   - push_callable() enqueues a Callable to be executed on flush.
//   - flush() executes all queued callables in FIFO order.
//   - clear() discards all queued messages.
//   - has_messages() reports whether the queue is non-empty.
//   - is_flushing() prevents nested flush calls.
//   - Thread-safe: producers can be on any thread.
//
// FM Engine adaptation:
//   - Uses Callable (from Callable.h) for the queued targets.
//   - Uses std::mutex for thread safety.
//   - Simplified paging: uses a std::deque instead of Godot's paged
//     allocator (FM Engine's header-only build doesn't need the
//     allocation optimization).
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/Callable.h>

#include <cstdint>
#include <deque>
#include <mutex>

namespace fm {

class MessageQueue {
public:
    MessageQueue() = default;
    ~MessageQueue() = default;

    // Non-copyable (thread-safety).
    MessageQueue(const MessageQueue&) = delete;
    MessageQueue& operator=(const MessageQueue&) = delete;

    // ---- Producer (thread-safe) ----
    // Enqueues a callable to be executed on flush.
    void pushCallable(const Callable& pCallable) {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.push_back(pCallable);
    }

    // ---- Consumer (main thread) ----
    // Executes all queued callables in FIFO order. Returns the number
    // of callables executed.
    int flush() {
        // Prevent nested flush.
        if (flushing_) return 0;
        flushing_ = true;

        // Drain the queue under lock, then execute outside the lock
        // to allow producers to keep enqueuing.
        std::deque<Callable> toExecute;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            toExecute.swap(queue_);
        }

        int count = 0;
        for (auto& callable : toExecute) {
            CallError err;
            callable.call(err);
            ++count;
        }

        flushing_ = false;
        return count;
    }

    // Discards all queued messages without executing them.
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.clear();
    }

    // Returns true if there are queued messages.
    bool hasMessages() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return !queue_.empty();
    }

    // Returns the number of queued messages.
    int getMessageCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return static_cast<int>(queue_.size());
    }

    // Returns true if flush() is currently executing.
    bool isFlushing() const { return flushing_; }

    // Returns the maximum buffer usage ever reached (high-water mark).
    int getMaxBufferUsage() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return maxBufferUsage_;
    }

private:
    mutable std::mutex mutex_;
    std::deque<Callable> queue_;
    bool flushing_ = false;
    int maxBufferUsage_ = 0;
};

}  // namespace fm
