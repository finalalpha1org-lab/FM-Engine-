// ============================================================================
// FM Engine — extra single-threaded WASI shims for Jolt Physics only
// (force-included by web-preview/build-wasm.sh for third_party/Jolt/*.cpp and
// engine/physics/Backends/JoltPhysicsBackend.cpp when FM_ENABLE_JOLT=1).
//
// Jolt's <Jolt/Core/Mutex.h> names std::thread (only for thread::id) and
// JobSystemWithBarrier calls std::this_thread::sleep_for while it waits for
// other workers. wasi-libc++ has no threads, and FM uses
// JobSystemSingleThreaded on the Web, where every job runs inline before the
// barrier is waited on. So these shims are never on a hot path, and there is
// no std::thread constructor: any code that tries to start a thread fails to
// compile.
// Emscripten and native builds do not include this header.
// ============================================================================
#pragma once
#include "fm_wasi_compat.h"
#if defined(__wasi__) && defined(_LIBCPP_HAS_NO_THREADS)
#include <chrono>
namespace std {
class thread {
public:
    class id {
    public:
        constexpr id() noexcept = default;
        friend constexpr bool operator==(id, id) noexcept { return true; }
        friend constexpr bool operator!=(id, id) noexcept { return false; }
    };
    thread() = delete;
    static unsigned hardware_concurrency() noexcept { return 1; }
};
namespace this_thread {
inline thread::id get_id() noexcept { return {}; }
inline void yield() noexcept {}
template <class R, class P> inline void sleep_for(const chrono::duration<R, P>&) noexcept {}
}  // namespace this_thread
}  // namespace std
#endif
