// ============================================================================
// FM Engine — Core: Thread
// Ported from Godot core/os/thread.{h,cpp}, drivers/unix/thread_posix.cpp and
// drivers/windows/thread_windows.cpp (MIT).
// ----------------------------------------------------------------------------
// Godot behaviour kept:
//   - Every Thread gets a process-unique ID from an atomic counter; MAIN_ID=1
//     is reserved for the thread that calls makeMainThread(); the caller ID
//     is thread_local (getCallerId / isMainThread are O(1)).
//   - start() refuses to restart a running Thread; waitToFinish() refuses to
//     join from the thread itself; the destructor detaches an unjoined thread
//     with a warning (Godot DEBUG warning).
//   - setName(): pthread_setname_np (Linux / macOS self-only / BSD / NetBSD),
//     SetThreadDescription on Windows 10 1607+ (looked up dynamically).
//   - Platform hooks: init / wrapper / term run around the callback (Godot
//     PlatformFunctions; used e.g. by script VMs to attach a stack).
//   - CACHE_LINE_BYTES for false-sharing padding.
//
// Improvements over Godot:
//   - Thread priority actually works: Godot declares set_priority but neither
//     the posix nor Windows driver implements it. FM uses SetThreadPriority,
//     QoS classes on macOS and per-thread nice values on Linux (raising
//     priority without privileges fails gracefully).
//   - Linux names longer than 15 bytes are truncated on a UTF-8 boundary
//     (Godot returns ERR_INVALID_PARAMETER from ERANGE and the name is lost).
//   - Threads not created through fm::Thread (std::thread, pools, foreign
//     libraries) get a unique ID lazily instead of sharing UNASSIGNED_ID.
//   - Callbacks may be any callable (std::function) as well as Godot's
//     C-style (Callback, void*).
//   - Exceptions escaping a thread callback are caught and reported through
//     an overridable handler instead of calling std::terminate.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <new>
#include <string>
#include <thread>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// <minwindef.h> defines `near` and `far` as empty macros (16-bit leftovers). They
// would erase fm::Camera::near/far and Mat4::perspective's parameters in any header
// included after this one (godot_core_test on MSVC). FAR/NEAR expand to them, so
// keep those valid (empty) for SDK headers that follow.
#undef near
#undef far
#undef NEAR
#undef FAR
#define NEAR
#define FAR
#else
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif
#if defined(__FreeBSD__) || defined(__OpenBSD__)
#include <pthread_np.h>
#endif
#endif

namespace fm {

class Thread {
public:
    using Callback = void (*)(void* pUserdata);
    using ID = std::uint64_t;
    enum : ID { UNASSIGNED_ID = 0, MAIN_ID = 1 };

    enum Priority { PRIORITY_LOW, PRIORITY_NORMAL, PRIORITY_HIGH };
    enum Error { OK = 0, UNAVAILABLE, INVALID_PARAMETER, ALREADY_IN_USE, CANT_CREATE };

    struct Settings {
        Priority priority = PRIORITY_NORMAL;
        std::string name;  // FM: applied inside the new thread before the callback
    };

    struct PlatformFunctions {
        std::function<void()> init;
        std::function<void(const std::function<void()>&)> wrapper;
        std::function<void()> term;
    };

    // Godot uses std::hardware_destructive_interference_size where available;
    // that value is ABI-unstable (GCC warns), so FM pins the conservative 128.
    static constexpr std::size_t CACHE_LINE_BYTES = 128;

    Thread() = default;
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;

    ~Thread() {
        if (id_ != UNASSIGNED_ID && thread_.joinable()) {
            warn("A Thread object is being destroyed without its completion having been realized. "
                 "Call waitToFinish() to ensure correct cleanup.");
            thread_.detach();
        }
    }

    static void setPlatformFunctions(PlatformFunctions pFns) { platform() = std::move(pFns); }
    static void setUncaughtExceptionHandler(std::function<void(ID, const char*)> pFn) { exceptionHandler() = std::move(pFn); }
    static void setWarningHandler(std::function<void(const char*)> pFn) { warningHandler() = std::move(pFn); }

    static void yield() { std::this_thread::yield(); }

    ID getId() const { return id_; }

    static ID getCallerId() {
        ID& id = callerId();
        if (id == UNASSIGNED_ID) id = nextId();  // FM: foreign threads get IDs lazily
        return id;
    }
    static ID getMainId() { return MAIN_ID; }
    static bool isMainThread() { return callerId() == MAIN_ID; }

    static void makeMainThread() {
        if (callerId() == MAIN_ID) return;
        bool expected = false;
        if (!mainAssigned().compare_exchange_strong(expected, true)) {
            warn("A second thread attempted to become the main thread.");
            return;
        }
        callerId() = MAIN_ID;
    }

    static void releaseMainThread() {
        if (callerId() != MAIN_ID) {
            warn("Trying to release main thread from a thread that isn't main.");
            return;
        }
        mainAssigned().store(false);
        callerId() = nextId();
    }

    // Godot Thread::start (C callback).
    ID start(Callback pCallback, void* pUser) { return start(pCallback, pUser, Settings()); }
    ID start(Callback pCallback, void* pUser, const Settings& pSettings) {
        return start([pCallback, pUser]() { pCallback(pUser); }, pSettings);
    }

    ID start(std::function<void()> pFn) { return start(std::move(pFn), Settings()); }
    ID start(std::function<void()> pFn, const Settings& pSettings) {
        if (id_ != UNASSIGNED_ID) {
            warn("A Thread object has been re-started without waitToFinish() having been called on it.");
            return UNASSIGNED_ID;
        }
        // id_ is published before the thread exists (Godot order) so the new
        // thread can safely observe it (e.g. the self-join check).
        ID id = nextId();
        id_ = id;
        try {
            thread_ = std::thread(&Thread::run, id, pSettings, std::move(pFn));
        } catch (const std::exception&) {
            id_ = UNASSIGNED_ID;  // FM: resource exhaustion → no ID, no crash
            return UNASSIGNED_ID;
        }
        return id;
    }

    bool isStarted() const { return id_ != UNASSIGNED_ID; }

    Error waitToFinish() {
        if (id_ == UNASSIGNED_ID) {
            warn("Attempt of waiting to finish on a thread that was never started.");
            return INVALID_PARAMETER;
        }
        if (id_ == getCallerId()) {
            warn("Threads can't wait to finish on themselves, another thread must wait.");
            return ALREADY_IN_USE;
        }
        thread_.join();
        thread_ = std::thread();
        id_ = UNASSIGNED_ID;
        return OK;
    }

    // Names the *calling* thread (Godot semantics).
    static Error setName(const std::string& pName) {
#if defined(_WIN32)
        using SetDescFn = HRESULT(WINAPI*)(HANDLE, PCWSTR);
        static SetDescFn fn = reinterpret_cast<SetDescFn>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription")));
        if (!fn) return UNAVAILABLE;
        int n = MultiByteToWideChar(CP_UTF8, 0, pName.c_str(), -1, nullptr, 0);
        if (n <= 0) return INVALID_PARAMETER;
        std::wstring w(static_cast<std::size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, pName.c_str(), -1, &w[0], n);
        return SUCCEEDED(fn(GetCurrentThread(), w.c_str())) ? OK : INVALID_PARAMETER;
#elif defined(__APPLE__)
        return pthread_setname_np(truncateUtf8(pName, 63).c_str()) == 0 ? OK : INVALID_PARAMETER;
#elif defined(__FreeBSD__) || defined(__OpenBSD__)
        pthread_set_name_np(pthread_self(), truncateUtf8(pName, 15).c_str());
        return OK;
#elif defined(__NetBSD__)
        return pthread_setname_np(pthread_self(), "%s", const_cast<char*>(truncateUtf8(pName, 15).c_str())) == 0
                   ? OK
                   : INVALID_PARAMETER;
#elif defined(__linux__) && defined(__GLIBC__)
        return pthread_setname_np(pthread_self(), truncateUtf8(pName, 15).c_str()) == 0 ? OK : INVALID_PARAMETER;
#else
        return UNAVAILABLE;
#endif
    }

    // Reads back the calling thread's OS-level name ("" when unsupported).
    static std::string getName() {
#if (defined(__linux__) && defined(__GLIBC__)) || defined(__APPLE__)
        char buf[64] = {0};
        if (pthread_getname_np(pthread_self(), buf, sizeof(buf)) == 0) return buf;
#endif
        return "";
    }

    // Applies a priority to the *calling* thread (FM: Godot never implements it).
    static Error setPriority(Priority p) {
#if defined(_WIN32)
        int v = p == PRIORITY_LOW ? THREAD_PRIORITY_BELOW_NORMAL
                                  : (p == PRIORITY_HIGH ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL);
        return SetThreadPriority(GetCurrentThread(), v) ? OK : INVALID_PARAMETER;
#elif defined(__APPLE__)
        qos_class_t q = p == PRIORITY_LOW ? QOS_CLASS_UTILITY
                                          : (p == PRIORITY_HIGH ? QOS_CLASS_USER_INTERACTIVE : QOS_CLASS_USER_INITIATED);
        return pthread_set_qos_class_self_np(q, 0) == 0 ? OK : INVALID_PARAMETER;
#elif defined(__linux__)
        // Linux nice values are per-thread (tid).
        int nice = p == PRIORITY_LOW ? 10 : (p == PRIORITY_HIGH ? -5 : 0);
        pid_t tid = static_cast<pid_t>(::syscall(SYS_gettid));
        if (::setpriority(PRIO_PROCESS, static_cast<id_t>(tid), nice) == 0) return OK;
        return p == PRIORITY_HIGH ? UNAVAILABLE : INVALID_PARAMETER;  // raising needs CAP_SYS_NICE
#else
        (void)p;
        return UNAVAILABLE;
#endif
    }

    // Truncates to at most pMaxBytes without splitting a UTF-8 sequence.
    static std::string truncateUtf8(const std::string& s, std::size_t pMaxBytes) {
        if (s.size() <= pMaxBytes) return s;
        std::size_t cut = pMaxBytes;
        while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
        return s.substr(0, cut);
    }

private:
    static void run(ID pId, Settings pSettings, std::function<void()> pFn) {
        callerId() = pId;
        if (!pSettings.name.empty()) setName(pSettings.name);
        if (pSettings.priority != PRIORITY_NORMAL) setPriority(pSettings.priority);
        const PlatformFunctions& pf = platform();
        if (pf.init) pf.init();
        try {
            if (pf.wrapper) pf.wrapper(pFn);
            else pFn();
        } catch (const std::exception& e) {
            reportException(pId, e.what());
        } catch (...) {
            reportException(pId, "unknown exception");
        }
        if (pf.term) pf.term();
    }

    static void reportException(ID pId, const char* pWhat) {
        if (exceptionHandler()) exceptionHandler()(pId, pWhat);
        else std::fprintf(stderr, "fm::Thread %llu: uncaught exception: %s\n", static_cast<unsigned long long>(pId), pWhat);
    }

    static void warn(const char* pMsg) {
        if (warningHandler()) warningHandler()(pMsg);
        else std::fprintf(stderr, "WARNING: %s\n", pMsg);
    }

    static ID nextId() { return counter().fetch_add(1) + 1; }

    static std::atomic<ID>& counter() {
        static std::atomic<ID> c{MAIN_ID};  // first nextId() → 2
        return c;
    }
    static ID& callerId() {
        static thread_local ID id = UNASSIGNED_ID;
        return id;
    }
    static std::atomic<bool>& mainAssigned() {
        static std::atomic<bool> b{false};
        return b;
    }
    static PlatformFunctions& platform() {
        static PlatformFunctions p;
        return p;
    }
    static std::function<void(ID, const char*)>& exceptionHandler() {
        static std::function<void(ID, const char*)> f;
        return f;
    }
    static std::function<void(const char*)>& warningHandler() {
        static std::function<void(const char*)> f;
        return f;
    }

    ID id_ = UNASSIGNED_ID;
    std::thread thread_;
};

}  // namespace fm
