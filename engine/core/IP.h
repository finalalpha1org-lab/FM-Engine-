// ============================================================================
// FM Engine — Core: IP (hostname resolver + local interfaces)
// Ported from Godot core/io/ip.{h,cpp}, drivers/unix/ip_unix.cpp and
// drivers/windows/ip_windows.cpp (commit 1d0a6fe, MIT).
// ----------------------------------------------------------------------------
// Kept 1:1 from Godot:
//   * Type {NONE, IPV4, IPV6, ANY}; ResolverStatus {NONE, WAITING, DONE, ERROR};
//     256 resolver slots; RESOLVER_INVALID_ID = -1.
//   * resolveHostname / resolveHostnameAddresses are synchronous and share a
//     cache keyed by (type, hostname) with the async queue; only non-empty
//     results are cached; clearCache(host) drops every type for that host.
//   * resolveHostnameQueueItem answers from the cache immediately, otherwise
//     wakes the resolver thread (or resolves inline when there is none).
//   * getaddrinfo hints: AF_INET / AF_INET6 / AF_UNSPEC + AI_ADDRCONFIG;
//     results de-duplicated in order.
//   * Interfaces: getifaddrs + if_nametoindex (POSIX), GetAdaptersAddresses
//     (Windows); getLocalAddresses flattens them.
//
// Fixed over Godot:
//   * Slot reuse race (ABA): Godot's thread resolves slot i without
//     remembering *which* request it was. If the request is erased and the
//     slot reused for another hostname meanwhile, the old answer is stored
//     as the new request's result. Every slot now carries a generation
//     number that the thread checks before publishing. eraseResolveItem
//     also takes the lock and clears the slot (Godot only resets status).
//   * Godot's IP destructor stops the thread after the derived platform
//     class is already destroyed while the thread may still call its
//     virtual _resolve_hostname. The platform code is a Backend owned by
//     IP and destroyed only after the thread has been joined.
//   * Windows: Godot's unicast-address loop `continue`s on a non-IP family
//     without advancing `address = address->Next` (endless loop). It also
//     passes GAA_FLAG_SKIP_FRIENDLY_NAME and then reads FriendlyName; FM
//     requests the friendly name and converts it from UTF-16.
//   * Hostnames containing NUL (which getaddrinfo would silently truncate,
//     resolving a *different* name) or longer than 253 bytes are rejected.
//   * Lost wake-ups are impossible: the thread waits on a pending counter
//     under the same mutex the queue uses.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include "IPAddress.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// Single-threaded WASI (no wasi-threads, no -pthread) ships a libc++ without
// std::mutex/std::thread. There the resolver always runs inline, so the
// primitives collapse to no-ops.
#if defined(__wasi__) && !defined(_REENTRANT)
#define FM_IP_NO_THREADS 1
#else
#define FM_IP_NO_THREADS 0
#include <condition_variable>
#include <mutex>
#include <thread>
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
// winsock2 must come before iphlpapi.
#include <iphlpapi.h>
#elif !defined(__wasi__)
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <net/if.h>  // Order matters on OpenBSD: keep last.
#endif

namespace fm {

namespace ip_detail {
#if FM_IP_NO_THREADS
struct Mutex { void lock() {} void unlock() {} };
template <class M> struct LockGuard { explicit LockGuard(M&) {} };
template <class M> struct UniqueLock { explicit UniqueLock(M&) {} void lock() {} void unlock() {} };
struct CondVar {
    void notify_one() {}
    void notify_all() {}
    template <class L, class P> void wait(L&, P) {}
};
struct Thread { bool joinable() const { return false; } void join() {} };
#else
using Mutex = std::mutex;
template <class M> using LockGuard = std::lock_guard<M>;
template <class M> using UniqueLock = std::unique_lock<M>;
using CondVar = std::condition_variable;
using Thread = std::thread;
#endif
}  // namespace ip_detail

#if defined(_WIN32)
namespace net_detail {
// WSAStartup is reference counted by Winsock; one process-wide reference
// taken on first use and released at exit.
inline bool ensureWinsock() {
    struct Init {
        bool ok = false;
        Init() { WSADATA d; ok = WSAStartup(MAKEWORD(2, 2), &d) == 0; }
        ~Init() { if (ok) WSACleanup(); }
    };
    static Init init;
    return init.ok;
}
}  // namespace net_detail
#endif

class IP {
public:
    enum ResolverStatus {
        RESOLVER_STATUS_NONE,
        RESOLVER_STATUS_WAITING,
        RESOLVER_STATUS_DONE,
        RESOLVER_STATUS_ERROR,
    };
    enum Type {
        TYPE_NONE = 0,
        TYPE_IPV4 = 1,
        TYPE_IPV6 = 2,
        TYPE_ANY = 3,
    };
    enum {
        RESOLVER_MAX_QUERIES = 256,
        RESOLVER_INVALID_ID = -1,
    };
    using ResolverID = int;

    struct InterfaceInfo {
        std::string name;
        std::string nameFriendly;
        std::string index;
        std::vector<IPAddress> ipAddresses;
    };

    // Platform code. Override in tests to simulate slow or failing DNS.
    struct Backend {
        virtual ~Backend() = default;
        virtual void resolveHostname(std::vector<IPAddress>& out, const std::string& host, Type type) const = 0;
        virtual void getLocalInterfaces(std::map<std::string, InterfaceInfo>& out) const = 0;
    };
    struct PlatformBackend;  // defined below

    // startThread=false resolves queued items inline (Godot's fallback when
    // its thread could not start).
    explicit IP(std::unique_ptr<Backend> backend = nullptr, bool startThread = true);
    ~IP() {
        {
            ip_detail::LockGuard<ip_detail::Mutex> lock(mutex_);
            abort_ = true;
        }
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
        // backend_ is destroyed after the thread is gone.
    }
    IP(const IP&) = delete;
    IP& operator=(const IP&) = delete;

    // Process-wide instance with the platform backend (Godot's singleton).
    static IP& getSingleton() {
        static IP instance;
        return instance;
    }

    // ---- synchronous -----------------------------------------------------------
    IPAddress resolveHostname(const std::string& host, Type type = TYPE_ANY) {
        auto list = resolveHostnameAddressList(host, type);
        return list.empty() ? IPAddress() : list.front();
    }
    std::vector<std::string> resolveHostnameAddresses(const std::string& host, Type type = TYPE_ANY) {
        std::vector<std::string> out;
        for (const auto& a : resolveHostnameAddressList(host, type)) out.push_back(a.toString());
        return out;
    }
    std::vector<IPAddress> resolveHostnameAddressList(const std::string& host, Type type = TYPE_ANY) {
        const std::string key = cacheKey(host, type);
        {
            ip_detail::LockGuard<ip_detail::Mutex> lock(mutex_);
            auto it = cache_.find(key);
            if (it != cache_.end()) return it->second;
        }
        std::vector<IPAddress> res;
        resolveChecked(res, host, type);  // unlocked: the thread keeps working
        if (!res.empty()) {
            ip_detail::LockGuard<ip_detail::Mutex> lock(mutex_);
            cache_[key] = res;
        }
        return res;
    }

    // ---- asynchronous ------------------------------------------------------------
    ResolverID resolveHostnameQueueItem(const std::string& host, Type type = TYPE_ANY) {
        ip_detail::UniqueLock<ip_detail::Mutex> lock(mutex_);
        ResolverID id = RESOLVER_INVALID_ID;
        for (int i = 0; i < RESOLVER_MAX_QUERIES; ++i) {
            if (queue_[i].status.load() == RESOLVER_STATUS_NONE) { id = i; break; }
        }
        if (id == RESOLVER_INVALID_ID) return id;  // Out of resolver queries.
        QueueItem& q = queue_[id];
        q.generation++;
        q.hostname = host;
        q.type = type;
        auto it = cache_.find(cacheKey(host, type));
        if (it != cache_.end()) {
            q.response = it->second;
            q.status.store(RESOLVER_STATUS_DONE);
            return id;
        }
        q.response.clear();
        q.status.store(RESOLVER_STATUS_WAITING);
        if (thread_.joinable()) {
            pending_++;
            lock.unlock();
            cv_.notify_one();
        } else {
            lock.unlock();
            resolveQueues();
        }
        return id;
    }
    ResolverStatus getResolveItemStatus(ResolverID id) const {
        if (id < 0 || id >= RESOLVER_MAX_QUERIES) return RESOLVER_STATUS_NONE;
        return static_cast<ResolverStatus>(queue_[id].status.load());
    }
    IPAddress getResolveItemAddress(ResolverID id) const {
        if (id < 0 || id >= RESOLVER_MAX_QUERIES) return IPAddress();
        ip_detail::LockGuard<ip_detail::Mutex> lock(mutex_);
        if (queue_[id].status.load() != RESOLVER_STATUS_DONE) return IPAddress();
        for (const auto& a : queue_[id].response) if (a.isValid()) return a;
        return IPAddress();
    }
    std::vector<std::string> getResolveItemAddresses(ResolverID id) const {
        std::vector<std::string> out;
        if (id < 0 || id >= RESOLVER_MAX_QUERIES) return out;
        ip_detail::LockGuard<ip_detail::Mutex> lock(mutex_);
        if (queue_[id].status.load() != RESOLVER_STATUS_DONE) return out;
        for (const auto& a : queue_[id].response) if (a.isValid()) out.push_back(a.toString());
        return out;
    }
    void eraseResolveItem(ResolverID id) {
        if (id < 0 || id >= RESOLVER_MAX_QUERIES) return;
        ip_detail::LockGuard<ip_detail::Mutex> lock(mutex_);
        QueueItem& q = queue_[id];
        q.generation++;  // a resolution in flight for this slot is now stale
        q.response.clear();
        q.hostname.clear();
        q.type = TYPE_NONE;
        q.status.store(RESOLVER_STATUS_NONE);
    }
    void clearCache(const std::string& host = "") {
        ip_detail::LockGuard<ip_detail::Mutex> lock(mutex_);
        if (host.empty()) { cache_.clear(); return; }
        for (Type t : {TYPE_NONE, TYPE_IPV4, TYPE_IPV6, TYPE_ANY}) cache_.erase(cacheKey(host, t));
    }

    // ---- interfaces ------------------------------------------------------------
    void getLocalInterfaces(std::map<std::string, InterfaceInfo>& out) const { backend_->getLocalInterfaces(out); }
    std::vector<IPAddress> getLocalAddresses() const {
        std::map<std::string, InterfaceInfo> ifs;
        getLocalInterfaces(ifs);
        std::vector<IPAddress> out;
        for (const auto& kv : ifs) for (const auto& a : kv.second.ipAddresses) out.push_back(a);
        return out;
    }

    static bool isAcceptableHostname(const std::string& host) {
        return !host.empty() && host.size() <= 253 && host.find('\0') == std::string::npos;
    }

private:
    struct QueueItem {
        std::atomic<int> status{RESOLVER_STATUS_NONE};
        std::uint64_t generation = 0;
        std::vector<IPAddress> response;
        std::string hostname;
        Type type = TYPE_NONE;
    };

    static std::string cacheKey(const std::string& host, Type type) { return std::to_string(static_cast<int>(type)) + host; }

    void resolveChecked(std::vector<IPAddress>& out, const std::string& host, Type type) const {
        if (!isAcceptableHostname(host)) return;
        backend_->resolveHostname(out, host, type);
    }

    void resolveQueues() {
        for (int i = 0; i < RESOLVER_MAX_QUERIES; i++) {
            if (queue_[i].status.load() != RESOLVER_STATUS_WAITING) continue;
            ip_detail::UniqueLock<ip_detail::Mutex> lock(mutex_);
            QueueItem& q = queue_[i];
            if (q.status.load() != RESOLVER_STATUS_WAITING) continue;
            const std::string host = q.hostname;
            const Type type = q.type;
            const std::uint64_t gen = q.generation;
            lock.unlock();
            // Never hold the lock while resolving.
            std::vector<IPAddress> response;
            resolveChecked(response, host, type);
            lock.lock();
            // Completed by someone else, erased, or erased *and reused*.
            if (q.status.load() != RESOLVER_STATUS_WAITING || q.generation != gen) continue;
            if (!response.empty()) cache_[cacheKey(host, type)] = response;
            q.response = std::move(response);
            q.status.store(q.response.empty() ? RESOLVER_STATUS_ERROR : RESOLVER_STATUS_DONE);
        }
    }

    void threadMain() {
        ip_detail::UniqueLock<ip_detail::Mutex> lock(mutex_);
        while (true) {
            cv_.wait(lock, [this] { return abort_ || pending_ > 0; });
            if (abort_) return;
            pending_ = 0;
            lock.unlock();
            resolveQueues();
            lock.lock();
        }
    }

    std::unique_ptr<Backend> backend_;
    QueueItem queue_[RESOLVER_MAX_QUERIES];
    std::unordered_map<std::string, std::vector<IPAddress>> cache_;
    mutable ip_detail::Mutex mutex_;
    ip_detail::CondVar cv_;
    int pending_ = 0;
    bool abort_ = false;
    ip_detail::Thread thread_;
};

// ============================================================================
// Platform backend (ip_unix.cpp / ip_windows.cpp)
// ============================================================================
struct IP::PlatformBackend : IP::Backend {
#if !defined(__wasi__)
    static IPAddress sockaddrToIP(const struct sockaddr* a) {
        IPAddress ip;
        if (a->sa_family == AF_INET) {
            const auto* in4 = reinterpret_cast<const struct sockaddr_in*>(a);
            ip.setIPv4(reinterpret_cast<const std::uint8_t*>(&in4->sin_addr));
        } else if (a->sa_family == AF_INET6) {
            const auto* in6 = reinterpret_cast<const struct sockaddr_in6*>(a);
            ip.setIPv6(reinterpret_cast<const std::uint8_t*>(&in6->sin6_addr));
        }
        return ip;
    }

    void resolveHostname(std::vector<IPAddress>& out, const std::string& host, Type type) const override {
#if defined(_WIN32)
        if (!net_detail::ensureWinsock()) return;
#endif
        struct addrinfo hints;
        std::memset(&hints, 0, sizeof hints);
        if (type == TYPE_IPV4) {
            hints.ai_family = AF_INET;
        } else if (type == TYPE_IPV6) {
            hints.ai_family = AF_INET6;
            hints.ai_flags = 0;
        } else {
            hints.ai_family = AF_UNSPEC;
            hints.ai_flags = AI_ADDRCONFIG;
        }
        hints.ai_flags &= ~AI_NUMERICHOST;
        struct addrinfo* result = nullptr;
        if (getaddrinfo(host.c_str(), nullptr, &hints, &result) != 0) return;
        for (struct addrinfo* n = result; n; n = n->ai_next) {
            if (!n->ai_addr) continue;
            IPAddress ip = sockaddrToIP(n->ai_addr);
            if (ip.isValid() && std::find(out.begin(), out.end(), ip) == out.end()) out.push_back(ip);
        }
        if (result) freeaddrinfo(result);
    }

#if defined(_WIN32)
    static std::string utf16ToUtf8(const wchar_t* w) {
        if (!w || !*w) return std::string();
        int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
        if (n <= 1) return std::string();
        std::string s(static_cast<std::size_t>(n - 1), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
        return s;
    }

    void getLocalInterfaces(std::map<std::string, InterfaceInfo>& out) const override {
        if (!net_detail::ensureWinsock()) return;
        ULONG size = 16 * 1024;
        std::vector<unsigned char> buf;
        ULONG err = ERROR_BUFFER_OVERFLOW;
        for (int attempt = 0; attempt < 4 && err == ERROR_BUFFER_OVERFLOW; ++attempt) {
            buf.assign(size, 0);
            err = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                       nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
        }
        if (err != NO_ERROR) return;
        for (auto* ad = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); ad; ad = ad->Next) {
            InterfaceInfo info;
            info.name = ad->AdapterName ? ad->AdapterName : "";
            info.nameFriendly = utf16ToUtf8(ad->FriendlyName);
            info.index = std::to_string(static_cast<unsigned long>(ad->IfIndex));
            for (auto* u = ad->FirstUnicastAddress; u; u = u->Next) {  // always advances
                const struct sockaddr* sa = u->Address.lpSockaddr;
                if (!sa || (sa->sa_family != AF_INET && sa->sa_family != AF_INET6)) continue;
                info.ipAddresses.push_back(sockaddrToIP(sa));
            }
            if (!info.ipAddresses.empty()) out[info.name] = std::move(info);
        }
    }
#else
    void getLocalInterfaces(std::map<std::string, InterfaceInfo>& out) const override {
        struct ifaddrs* list = nullptr;
        if (getifaddrs(&list) != 0) return;
        for (struct ifaddrs* ifa = list; ifa; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || !ifa->ifa_name) continue;
            const int family = ifa->ifa_addr->sa_family;
            if (family != AF_INET && family != AF_INET6) continue;
            auto it = out.find(ifa->ifa_name);
            if (it == out.end()) {
                InterfaceInfo info;
                info.name = ifa->ifa_name;
                info.nameFriendly = ifa->ifa_name;
                info.index = std::to_string(if_nametoindex(ifa->ifa_name));
                it = out.emplace(info.name, std::move(info)).first;
            }
            it->second.ipAddresses.push_back(sockaddrToIP(ifa->ifa_addr));
        }
        freeifaddrs(list);
    }
#endif
#else  // __wasi__: no resolver, no interfaces
    void resolveHostname(std::vector<IPAddress>&, const std::string&, Type) const override {}
    void getLocalInterfaces(std::map<std::string, InterfaceInfo>&) const override {}
#endif
};

inline IP::IP(std::unique_ptr<Backend> backend, bool startThread)
    : backend_(backend ? std::move(backend) : std::unique_ptr<Backend>(new PlatformBackend())) {
#if FM_IP_NO_THREADS
    (void)startThread;  // always inline
#else
    if (startThread) thread_ = std::thread([this] { threadMain(); });
#endif
}

}  // namespace fm
