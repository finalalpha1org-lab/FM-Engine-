#pragma once
// FM Engine — Emscripten/Wasm compatibility shims.
//
// Emscripten's libc++ does not provide pthread synchronization primitives
// (std::mutex, std::lock_guard, etc.) unless -pthread is enabled. The web
// build is single-threaded, so these no-op replacements provide the same
// API surface without any synchronization overhead. They are only compiled
// when __EMSCRIPTEN__ is defined; native builds use the real <mutex>.

#include <utility>

namespace fm {

// No-op mutex: lock()/unlock() do nothing — single-threaded wasm has no
// concurrent access to synchronize.
struct NoOpMutex {
    void lock() {}
    void unlock() {}
    bool try_lock() { return true; }
};

// No-op lock_guard: calls lock() on construction, unlock() on destruction.
template <typename MutexType>
class NoOpLockGuard {
public:
    explicit NoOpLockGuard(MutexType& m) : m_(m) { m_.lock(); }
    ~NoOpLockGuard() { m_.unlock(); }
    NoOpLockGuard(const NoOpLockGuard&) = delete;
    NoOpLockGuard& operator=(const NoOpLockGuard&) = delete;

private:
    MutexType& m_;
};

} // namespace fm
