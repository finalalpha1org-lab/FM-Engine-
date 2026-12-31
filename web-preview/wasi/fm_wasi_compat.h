// ============================================================================
// FM Engine — single-threaded WASI compatibility (force-included by
// web-preview/build-wasm.sh when building with zig >= 0.14 for wasm32-wasi;
// zig 0.13 cannot link libc++ for wasi at all).
//
// wasi-libc++ is built without threads (_LIBCPP_HAS_NO_THREADS), so
// <mutex> declares nothing. The browser module is single-threaded, so the
// lock types are no-ops — exactly what Emscripten links when -pthread is
// off. Emscripten builds do not include this header.
// ============================================================================
#pragma once
#if defined(__wasi__)
#include <__config>
#if defined(_LIBCPP_HAS_NO_THREADS)
#include <chrono>
#include <system_error>
// libc++ (zig >= 0.14) defines the lock tags and lock_guard even without
// threads; reuse them so <mutex> and this header agree.
#include <__mutex/tag_types.h>
#include <__mutex/lock_guard.h>
namespace std {
struct mutex {
    constexpr mutex() noexcept = default;
    mutex(const mutex&) = delete;
    mutex& operator=(const mutex&) = delete;
    void lock() {}
    bool try_lock() { return true; }
    void unlock() {}
};
struct recursive_mutex : mutex {};
struct shared_mutex : mutex {
    void lock_shared() {}
    bool try_lock_shared() { return true; }
    void unlock_shared() {}
};
template <class M> struct unique_lock {
    unique_lock() = default;
    explicit unique_lock(M& m) : m_(&m), owns_(true) { m.lock(); }
    unique_lock(M& m, defer_lock_t) : m_(&m) {}
    unique_lock(M& m, adopt_lock_t) : m_(&m), owns_(true) {}
    ~unique_lock() { if (owns_ && m_) m_->unlock(); }
    void lock() { if (m_) { m_->lock(); owns_ = true; } }
    void unlock() { if (m_) { m_->unlock(); owns_ = false; } }
    bool owns_lock() const { return owns_; }
    M* mutex() const { return m_; }
private:
    M* m_ = nullptr;
    bool owns_ = false;
};
template <class M> struct shared_lock : unique_lock<M> { using unique_lock<M>::unique_lock; };
// Inherited constructors do not take part in class template argument deduction,
// so `std::shared_lock lock(m);` needs explicit guides (as with the real one).
template <class M> shared_lock(M&) -> shared_lock<M>;
template <class M> shared_lock(M&, defer_lock_t) -> shared_lock<M>;
template <class M> shared_lock(M&, adopt_lock_t) -> shared_lock<M>;
template <class... M> struct scoped_lock {
    explicit scoped_lock(M&...) {}
};
}  // namespace std
#endif
#endif
