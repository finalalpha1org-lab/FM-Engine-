// ============================================================================
// FM Engine — Core: NetSocket (TCP / UDP / Unix-domain sockets)
// Ported from Godot core/io/net_socket.{h,cpp}, drivers/unix/net_socket_unix.*
// and drivers/windows/net_socket_winsock.* (commit 1d0a6fe, MIT). POSIX and
// Winsock live in one class, like FM's OS.h / FileAccess.h ports.
// ----------------------------------------------------------------------------
// Kept 1:1 from Godot:
//   * API: open(family, type, ipType&) / close / bind / listen /
//     connectToHost / poll / recv / recvfrom(peek) / send / sendto / accept /
//     isOpen / getAvailableBytes / getSocketAddress / setBroadcastingEnabled /
//     setBlockingEnabled / setIPv6OnlyEnabled / setTCPNoDelayEnabled /
//     setReuseAddressEnabled / joinMulticastGroup / leaveMulticastGroup.
//   * Error codes: OK, ERR_BUSY (would block / in progress), FAILED,
//     ERR_OUT_OF_MEMORY (ENOBUFS / WSAEMSGSIZE), ERR_UNCONFIGURED (not open),
//     ERR_UNAVAILABLE (bind failed), ERR_INVALID_PARAMETER,
//     ERR_ALREADY_IN_USE, ERR_UNAUTHORIZED.
//   * TYPE_ANY opens a dual-stack IPv6 socket and falls back to IPv4 —
//     rewriting the caller's ipType, exactly like Godot. IPv4 addresses are
//     IPv4-mapped (IPAddress), so they work on dual-stack sockets as-is.
//   * UDP sockets start with broadcasting disabled; bind/listen/connect
//     failures close the socket; accepted sockets are non-blocking.
//   * Windows: SO_REUSEADDR is never set (it means "steal the port" there),
//     UDP WSAECONNRESET / WSAENETRESET reporting is switched off, poll uses
//     select() (WSAPoll is broken), Unix-domain sockets are unavailable.
//
// Fixed / hardened over Godot:
//   * EINTR: connect() reports ERR_BUSY (POSIX: the connection continues
//     asynchronously) instead of closing the socket; recv/send/recvfrom/
//     sendto/accept retry; poll() retries with the remaining timeout.
//     Godot turns a signal (e.g. SIGCHLD from OS::execute) into FAILED.
//   * poll(): POLLNVAL is an error (Godot reports a closed descriptor as
//     ready).
//   * Close-on-exec is atomic (SOCK_CLOEXEC / accept4) where available;
//     Godot sets FD_CLOEXEC after socket() — a fork in another thread in
//     between leaks the socket — and never sets it on accepted Unix-domain
//     sockets. setCloseOnExecEnabled(false) really clears it (Godot ignores
//     the argument). Windows sockets are created non-inheritable
//     (WSA_FLAG_NO_HANDLE_INHERIT, HANDLE_FLAG_INHERIT cleared on accept).
//   * Unix-domain bind: Godot marks the path for unlink *before* bind(), so
//     a failed bind deletes whatever another process created there, and it
//     unlinks an existing socket file even when a live server is listening
//     on it. FM probes the existing socket first (ERR_ALREADY_IN_USE when
//     someone accepts), uses lstat (a symlink is never removed), and marks
//     the path only after bind() succeeded.
//   * sun_path limit: Godot's _unix_set_sockaddr rejects paths of
//     sizeof(sun_path)-1 bytes that fit (off by one against _can_use_path).
//   * Windows: SIO_UDP_CONNRESET / SIO_UDP_NETRESET go through WSAIoctl
//     (ioctlsocket is only documented for FIONBIO/FIONREAD/SIOCATMARK); a
//     UDP WSAECONNRESET / WSAENETRESET that still arrives is reported as
//     ERR_BUSY instead of FAILED.
//   * Multicast: an empty interface name lets the OS pick the interface
//     (INADDR_ANY / index 0) instead of failing.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include "ErrorList.h"
#include "IP.h"
#include "IPAddress.h"

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>

#if defined(_WIN32)
#include <mswsock.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#if !defined(SIO_UDP_CONNRESET)
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#if !defined(SIO_UDP_NETRESET)
#define SIO_UDP_NETRESET _WSAIOW(IOC_VENDOR, 15)
#endif
#if !defined(WSA_FLAG_NO_HANDLE_INHERIT)
#define WSA_FLAG_NO_HANDLE_INHERIT 0x80
#endif
#elif !defined(__wasi__)
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>
// BSD calls these IPV6_JOIN_GROUP / IPV6_LEAVE_GROUP.
#if !defined(IPV6_ADD_MEMBERSHIP) && defined(IPV6_JOIN_GROUP)
#define IPV6_ADD_MEMBERSHIP IPV6_JOIN_GROUP
#endif
#if !defined(IPV6_DROP_MEMBERSHIP) && defined(IPV6_LEAVE_GROUP)
#define IPV6_DROP_MEMBERSHIP IPV6_LEAVE_GROUP
#endif
#endif

namespace fm {

class NetSocket {
public:
    enum PollType : std::int32_t { POLL_TYPE_IN, POLL_TYPE_OUT, POLL_TYPE_IN_OUT };
    enum Type : std::int32_t { TYPE_NONE, TYPE_TCP, TYPE_UDP };
    enum class Family { NONE, INET, UNIX };

    class Address {
        Family family_ = Family::NONE;
        std::string path_;
        IPAddress ip_;
        std::uint16_t port_ = 0;

    public:
        Family getFamily() const { return family_; }
        bool isInet() const { return family_ == Family::INET; }
        bool isUnix() const { return family_ == Family::UNIX; }
        bool isValid() const { return isInet() || isUnix(); }
        const IPAddress& ip() const { return ip_; }
        std::uint16_t port() const { return port_; }
        const std::string& getPath() const { return path_; }

        Address() = default;
        Address(const IPAddress& ip, std::uint16_t port) : family_(Family::INET), ip_(ip), port_(port) {}
        explicit Address(const std::string& unixPath) : family_(Family::UNIX), path_(unixPath) {}
    };

#if defined(_WIN32)
    using Handle = SOCKET;
    static constexpr Handle kInvalid = INVALID_SOCKET;
#else
    using Handle = int;
    static constexpr Handle kInvalid = -1;
#endif

    NetSocket() = default;
    ~NetSocket() { close(); }
    NetSocket(const NetSocket&) = delete;
    NetSocket& operator=(const NetSocket&) = delete;

    static std::shared_ptr<NetSocket> create() { return std::make_shared<NetSocket>(); }

    // ------------------------------------------------------------------------
    Error open(Family family, Type sockType, IP::Type& ipType) {
        if (isOpen()) return ERR_ALREADY_IN_USE;
        switch (family) {
            case Family::INET: return inetOpen(sockType, ipType);
            case Family::UNIX: return unixOpen();
            default: return ERR_INVALID_PARAMETER;
        }
    }
    Error open(Type sockType, IP::Type& ipType) { return open(Family::INET, sockType, ipType); }

    void close() {
        if (sock_ != kInvalid) {
#if defined(_WIN32)
            closesocket(sock_);
#elif !defined(__wasi__)
            ::close(sock_);
            if (family_ == Family::UNIX && unlinkOnClose_) ::unlink(unixPath_.c_str());
#endif
        }
        unlinkOnClose_ = false;
        unixPath_.clear();
        sock_ = kInvalid;
        family_ = Family::NONE;
        ipType_ = IP::TYPE_NONE;
        isStream_ = false;
    }

    Error bind(const Address& addr) {
        if (!isOpen()) return ERR_UNCONFIGURED;
        if (family_ != addr.getFamily()) return ERR_INVALID_PARAMETER;
        switch (addr.getFamily()) {
            case Family::INET: return inetBind(addr.ip(), addr.port());
            case Family::UNIX: return unixBind(addr.getPath());
            default: return ERR_INVALID_PARAMETER;
        }
    }

    Error listen(int maxPending) {
        if (!isOpen()) return ERR_UNCONFIGURED;
#if defined(__wasi__)
        (void)maxPending;
        return ERR_UNAVAILABLE;
#else
        if (::listen(sock_, maxPending) != 0) {
            close();
            return FAILED;
        }
        return OK;
#endif
    }

    Error connectToHost(const Address& addr) {
        if (!isOpen()) return ERR_UNCONFIGURED;
        if (family_ != addr.getFamily()) return ERR_INVALID_PARAMETER;
        switch (addr.getFamily()) {
            case Family::INET: return inetConnect(addr.ip(), addr.port());
            case Family::UNIX: return unixConnect(addr.getPath());
            default: return ERR_INVALID_PARAMETER;
        }
    }

    // timeout in ms; negative blocks. OK = ready, ERR_BUSY = timed out.
    Error poll(PollType type, int timeoutMs) const {
        if (!isOpen()) return ERR_UNCONFIGURED;
#if defined(_WIN32)
        fd_set rd, wr, ex;
        FD_ZERO(&rd);
        FD_ZERO(&wr);
        FD_ZERO(&ex);
        FD_SET(sock_, &ex);
        fd_set* rdp = nullptr;
        fd_set* wrp = nullptr;
        if (type == POLL_TYPE_IN || type == POLL_TYPE_IN_OUT) { FD_SET(sock_, &rd); rdp = &rd; }
        if (type == POLL_TYPE_OUT || type == POLL_TYPE_IN_OUT) { FD_SET(sock_, &wr); wrp = &wr; }
        struct timeval tv = {timeoutMs / 1000, (timeoutMs % 1000) * 1000};
        int ret = select(1, rdp, wrp, &ex, timeoutMs >= 0 ? &tv : nullptr);
        if (ret == SOCKET_ERROR) return FAILED;
        if (ret == 0) return ERR_BUSY;
        if (FD_ISSET(sock_, &ex)) return FAILED;
        if ((rdp && FD_ISSET(sock_, rdp)) || (wrp && FD_ISSET(sock_, wrp))) return OK;
        return ERR_BUSY;
#elif defined(__wasi__)
        (void)type; (void)timeoutMs;
        return ERR_UNAVAILABLE;
#else
        struct pollfd pfd;
        pfd.fd = sock_;
        pfd.events = type == POLL_TYPE_IN ? POLLIN : type == POLL_TYPE_OUT ? POLLOUT : (POLLIN | POLLOUT);
        pfd.revents = 0;
        using Clock = std::chrono::steady_clock;
        const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs < 0 ? 0 : timeoutMs);
        int ret;
        int wait = timeoutMs;
        while ((ret = ::poll(&pfd, 1, wait)) < 0 && errno == EINTR) {
            if (timeoutMs >= 0) {
                auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
                wait = left > 0 ? static_cast<int>(left) : 0;
            }
        }
        if (ret < 0 || (pfd.revents & (POLLERR | POLLNVAL))) return FAILED;
        if (ret == 0) return ERR_BUSY;
        return OK;
#endif
    }

    Error recv(std::uint8_t* buffer, int len, int& rRead) {
        if (!isOpen()) return ERR_UNCONFIGURED;
#if defined(_WIN32)
        rRead = ::recv(sock_, reinterpret_cast<char*>(buffer), len, 0);
#elif defined(__wasi__)
        (void)buffer; (void)len; rRead = -1; return ERR_UNAVAILABLE;
#else
        do { rRead = static_cast<int>(::recv(sock_, buffer, static_cast<size_t>(len), 0)); } while (rRead < 0 && errno == EINTR);
#endif
        return rRead < 0 ? ioError() : OK;
    }

    Error recvfrom(std::uint8_t* buffer, int len, int& rRead, IPAddress& rIP, std::uint16_t& rPort, bool peek = false) {
        if (!isOpen()) return ERR_UNCONFIGURED;
        if (family_ != Family::INET) return ERR_UNAVAILABLE;
#if defined(__wasi__)
        (void)buffer; (void)len; (void)rIP; (void)rPort; (void)peek; rRead = -1; return ERR_UNAVAILABLE;
#else
        struct sockaddr_storage from;
        socklen_t flen = sizeof from;
        std::memset(&from, 0, sizeof from);
#if defined(_WIN32)
        rRead = ::recvfrom(sock_, reinterpret_cast<char*>(buffer), len, peek ? MSG_PEEK : 0,
                           reinterpret_cast<struct sockaddr*>(&from), &flen);
#else
        do {
            flen = sizeof from;
            rRead = static_cast<int>(::recvfrom(sock_, buffer, static_cast<size_t>(len), peek ? MSG_PEEK : 0,
                                                reinterpret_cast<struct sockaddr*>(&from), &flen));
        } while (rRead < 0 && errno == EINTR);
#endif
        if (rRead < 0) return ioError();
        if (from.ss_family == AF_INET || from.ss_family == AF_INET6) {
            setIPPort(&from, &rIP, &rPort);
            return OK;
        }
        return FAILED;  // Unsupported family: should never happen.
#endif
    }

    Error send(const std::uint8_t* buffer, int len, int& rSent) {
        if (!isOpen()) return ERR_UNCONFIGURED;
#if defined(_WIN32)
        rSent = ::send(sock_, reinterpret_cast<const char*>(buffer), len, 0);
#elif defined(__wasi__)
        (void)buffer; (void)len; rSent = -1; return ERR_UNAVAILABLE;
#else
        int flags = 0;
#ifdef MSG_NOSIGNAL
        if (isStream_ || family_ == Family::UNIX) flags = MSG_NOSIGNAL;
#endif
        do { rSent = static_cast<int>(::send(sock_, buffer, static_cast<size_t>(len), flags)); } while (rSent < 0 && errno == EINTR);
#endif
        return rSent < 0 ? ioError() : OK;
    }

    Error sendto(const std::uint8_t* buffer, int len, int& rSent, const IPAddress& ip, std::uint16_t port) {
        if (!isOpen()) return ERR_UNCONFIGURED;
        if (family_ != Family::INET) return ERR_UNAVAILABLE;
#if defined(__wasi__)
        (void)buffer; (void)len; (void)ip; (void)port; rSent = -1; return ERR_UNAVAILABLE;
#else
        struct sockaddr_storage addr;
        size_t addrSize = setAddrStorage(&addr, ip, port, ipType_);
        if (addrSize == 0) { rSent = -1; return ERR_INVALID_PARAMETER; }
#if defined(_WIN32)
        rSent = ::sendto(sock_, reinterpret_cast<const char*>(buffer), len, 0,
                         reinterpret_cast<struct sockaddr*>(&addr), static_cast<int>(addrSize));
#else
        do {
            rSent = static_cast<int>(::sendto(sock_, buffer, static_cast<size_t>(len), 0,
                                              reinterpret_cast<struct sockaddr*>(&addr), static_cast<socklen_t>(addrSize)));
        } while (rSent < 0 && errno == EINTR);
#endif
        return rSent < 0 ? ioError() : OK;
#endif
    }

    std::shared_ptr<NetSocket> accept(Address& rAddr) {
        if (!isOpen()) return nullptr;
#if defined(__wasi__)
        (void)rAddr;
        return nullptr;
#else
        struct sockaddr_storage their;
        socklen_t size = sizeof their;
        Handle fd = kInvalid;
#if defined(_WIN32)
        fd = ::accept(sock_, reinterpret_cast<struct sockaddr*>(&their), &size);
        if (fd == kInvalid) return nullptr;
        SetHandleInformation(reinterpret_cast<HANDLE>(fd), HANDLE_FLAG_INHERIT, 0);
#else
        do {
            size = sizeof their;
#if defined(__linux__) && defined(SOCK_CLOEXEC)
            fd = ::accept4(sock_, reinterpret_cast<struct sockaddr*>(&their), &size, SOCK_CLOEXEC);
#else
            fd = ::accept(sock_, reinterpret_cast<struct sockaddr*>(&their), &size);
#endif
        } while (fd == kInvalid && errno == EINTR);
        if (fd == kInvalid) return nullptr;
#endif
        auto ns = std::make_shared<NetSocket>();
        ns->sock_ = fd;
        ns->family_ = family_;
        ns->ipType_ = ipType_;
        ns->isStream_ = isStream_;
#if !defined(_WIN32)
        ns->setCloseOnExecEnabled(true);  // no-op cost when accept4 already did it
#if defined(SO_NOSIGPIPE)
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
#endif
        if (family_ == Family::INET) {
            IPAddress ip;
            std::uint16_t port = 0;
            setIPPort(&their, &ip, &port);
            rAddr = Address(ip, port);
        } else {
            ns->unixPath_ = unixPath_;  // never unlinked by the accepted end
            rAddr = Address(unixPath_);
        }
        ns->setBlockingEnabled(false);
        return ns;
#endif
    }

    bool isOpen() const { return sock_ != kInvalid; }

    int getAvailableBytes() const {
        if (!isOpen()) return -1;
#if defined(_WIN32)
        u_long len = 0;
        if (ioctlsocket(sock_, FIONREAD, &len) != 0) return -1;
        return static_cast<int>(len);
#elif defined(__wasi__)
        return -1;
#else
        int len = 0;
        if (ioctl(sock_, FIONREAD, &len) == -1) return -1;
        return len;
#endif
    }

    Error getSocketAddress(Address* rAddr) const {
        if (!isOpen()) return FAILED;
        if (family_ == Family::UNIX) {
            if (rAddr) *rAddr = Address(unixPath_);
            return OK;
        }
        if (family_ != Family::INET) return FAILED;
#if defined(__wasi__)
        (void)rAddr;
        return FAILED;
#else
        struct sockaddr_storage sa;
        socklen_t len = sizeof sa;
        if (getsockname(sock_, reinterpret_cast<struct sockaddr*>(&sa), &len) != 0) return FAILED;
        IPAddress ip;
        std::uint16_t port = 0;
        setIPPort(&sa, &ip, &port);
        if (rAddr) *rAddr = Address(ip, port);
        return OK;
#endif
    }

    // ---- options ---------------------------------------------------------------
    Error setBroadcastingEnabled(bool enabled) {
        if (!isOpen()) return ERR_UNCONFIGURED;
        if (ipType_ == IP::TYPE_IPV6) return ERR_UNAVAILABLE;  // IPv6 has no broadcast.
#if defined(__wasi__)
        (void)enabled;
        return ERR_UNAVAILABLE;
#else
        return setOpt(SOL_SOCKET, SO_BROADCAST, enabled ? 1 : 0) ? OK : FAILED;
#endif
    }
    void setBlockingEnabled(bool enabled) {
        if (!isOpen()) return;
#if defined(_WIN32)
        u_long par = enabled ? 0 : 1;
        ioctlsocket(sock_, FIONBIO, &par);
#elif !defined(__wasi__)
        int opts = fcntl(sock_, F_GETFL);
        fcntl(sock_, F_SETFL, enabled ? (opts & ~O_NONBLOCK) : (opts | O_NONBLOCK));
#else
        (void)enabled;
#endif
    }
    void setIPv6OnlyEnabled(bool enabled) {
        if (!isOpen() || ipType_ == IP::TYPE_IPV4) return;  // IPv6 sockets only.
#if defined(__wasi__)
        (void)enabled;
#else
        setOpt(IPPROTO_IPV6, IPV6_V6ONLY, enabled ? 1 : 0);
#endif
    }
    void setTCPNoDelayEnabled(bool enabled) {
        if (!isOpen() || !isStream_ || family_ != Family::INET) return;  // TCP only.
#if defined(__wasi__)
        (void)enabled;
#else
        setOpt(IPPROTO_TCP, TCP_NODELAY, enabled ? 1 : 0);
#endif
    }
    void setReuseAddressEnabled(bool enabled) {
        if (!isOpen()) return;
#if defined(_WIN32) || defined(__wasi__)
        (void)enabled;  // Windows: SO_REUSEADDR means SO_REUSEPORT, never set it.
#else
        setOpt(SOL_SOCKET, SO_REUSEADDR, enabled ? 1 : 0);
#endif
    }
    void setCloseOnExecEnabled(bool enabled) {
        if (!isOpen()) return;
#if defined(_WIN32)
        SetHandleInformation(reinterpret_cast<HANDLE>(sock_), HANDLE_FLAG_INHERIT, enabled ? 0 : HANDLE_FLAG_INHERIT);
#elif !defined(__wasi__)
        int opts = fcntl(sock_, F_GETFD);
        if (opts >= 0) fcntl(sock_, F_SETFD, enabled ? (opts | FD_CLOEXEC) : (opts & ~FD_CLOEXEC));
#else
        (void)enabled;
#endif
    }
    bool isCloseOnExecEnabled() const {
        if (!isOpen()) return false;
#if defined(_WIN32)
        DWORD flags = 0;
        return GetHandleInformation(reinterpret_cast<HANDLE>(sock_), &flags) && !(flags & HANDLE_FLAG_INHERIT);
#elif !defined(__wasi__)
        int opts = fcntl(sock_, F_GETFD);
        return opts >= 0 && (opts & FD_CLOEXEC);
#else
        return false;
#endif
    }

    Error joinMulticastGroup(const IPAddress& group, const std::string& ifName) { return changeMulticastGroup(group, ifName, true); }
    Error leaveMulticastGroup(const IPAddress& group, const std::string& ifName) { return changeMulticastGroup(group, ifName, false); }

    // ---- introspection (FM) ----------------------------------------------------
    Family getFamily() const { return family_; }
    IP::Type getIPType() const { return ipType_; }
    bool isStream() const { return isStream_; }
    Handle nativeHandle() const { return sock_; }

    // Godot's _set_addr_storage / _set_ip_port (public statics there too).
#if !defined(__wasi__)
    static size_t setAddrStorage(struct sockaddr_storage* addr, const IPAddress& ip, std::uint16_t port, IP::Type ipType) {
        std::memset(addr, 0, sizeof(struct sockaddr_storage));
        if (ipType == IP::TYPE_IPV6 || ipType == IP::TYPE_ANY) {
            // IPv6-only socket with an IPv4 address.
            if (!ip.isWildcard() && ipType == IP::TYPE_IPV6 && ip.isIPv4()) return 0;
            auto* a6 = reinterpret_cast<struct sockaddr_in6*>(addr);
            a6->sin6_family = AF_INET6;
            a6->sin6_port = htons(port);
            if (ip.isValid()) std::memcpy(&a6->sin6_addr, ip.getIPv6(), 16);
            else a6->sin6_addr = in6addr_any;
            return sizeof(struct sockaddr_in6);
        }
        // IPv4 socket with an IPv6 address.
        if (!ip.isWildcard() && !ip.isIPv4()) return 0;
        auto* a4 = reinterpret_cast<struct sockaddr_in*>(addr);
        a4->sin_family = AF_INET;
        a4->sin_port = htons(port);
        if (ip.isValid()) std::memcpy(&a4->sin_addr, ip.getIPv4(), 4);
        else a4->sin_addr.s_addr = htonl(INADDR_ANY);
        return sizeof(struct sockaddr_in);
    }
    static void setIPPort(const struct sockaddr_storage* addr, IPAddress* rIP, std::uint16_t* rPort) {
        if (addr->ss_family == AF_INET) {
            const auto* a4 = reinterpret_cast<const struct sockaddr_in*>(addr);
            if (rIP) rIP->setIPv4(reinterpret_cast<const std::uint8_t*>(&a4->sin_addr));
            if (rPort) *rPort = ntohs(a4->sin_port);
        } else if (addr->ss_family == AF_INET6) {
            const auto* a6 = reinterpret_cast<const struct sockaddr_in6*>(addr);
            if (rIP) rIP->setIPv6(reinterpret_cast<const std::uint8_t*>(&a6->sin6_addr));
            if (rPort) *rPort = ntohs(a6->sin6_port);
        }
    }
#endif

    // Godot's NetError + _get_socket_error, exposed for tests.
    enum NetError {
        ERR_NET_WOULD_BLOCK,
        ERR_NET_IS_CONNECTED,
        ERR_NET_IN_PROGRESS,
        ERR_NET_ADDRESS_INVALID_OR_UNAVAILABLE,
        ERR_NET_UNAUTHORIZED,
        ERR_NET_BUFFER_TOO_SMALL,
        ERR_NET_OTHER,
    };
    static NetError classifyError(int code) {
#if defined(_WIN32)
        if (code == WSAEISCONN) return ERR_NET_IS_CONNECTED;
        if (code == WSAEINPROGRESS || code == WSAEALREADY) return ERR_NET_IN_PROGRESS;
        if (code == WSAEWOULDBLOCK) return ERR_NET_WOULD_BLOCK;
        if (code == WSAEADDRINUSE || code == WSAEADDRNOTAVAIL) return ERR_NET_ADDRESS_INVALID_OR_UNAVAILABLE;
        if (code == WSAEACCES) return ERR_NET_UNAUTHORIZED;
        if (code == WSAEMSGSIZE || code == WSAENOBUFS) return ERR_NET_BUFFER_TOO_SMALL;
        return ERR_NET_OTHER;
#else
        if (code == EISCONN) return ERR_NET_IS_CONNECTED;
        if (code == EINPROGRESS || code == EALREADY || code == EINTR) return ERR_NET_IN_PROGRESS;  // EINTR: FM
        if (code == EAGAIN || code == EWOULDBLOCK) return ERR_NET_WOULD_BLOCK;
        if (code == EADDRINUSE || code == EINVAL || code == EADDRNOTAVAIL) return ERR_NET_ADDRESS_INVALID_OR_UNAVAILABLE;
        if (code == EACCES) return ERR_NET_UNAUTHORIZED;
        if (code == ENOBUFS) return ERR_NET_BUFFER_TOO_SMALL;
        return ERR_NET_OTHER;
#endif
    }
    static int lastErrorCode() {
#if defined(_WIN32)
        return WSAGetLastError();
#else
        return errno;
#endif
    }

private:
    Handle sock_ = kInvalid;
    Family family_ = Family::NONE;
    IP::Type ipType_ = IP::TYPE_NONE;
    bool isStream_ = false;
    std::string unixPath_;
    bool unlinkOnClose_ = false;

    bool setOpt(int level, int name, int value) {
#if defined(_WIN32)
        return setsockopt(sock_, level, name, reinterpret_cast<const char*>(&value), sizeof value) == 0;
#elif defined(__wasi__)
        (void)level; (void)name; (void)value;
        return false;
#else
        return setsockopt(sock_, level, name, &value, sizeof value) == 0;
#endif
    }

    // Shared tail of recv/recvfrom/send/sendto failures.
    Error ioError() const {
        const int code = lastErrorCode();
#if defined(_WIN32)
        // ICMP "port unreachable" from an earlier sendto: not a socket failure.
        if (!isStream_ && (code == WSAECONNRESET || code == WSAENETRESET)) return ERR_BUSY;
#endif
        const NetError err = classifyError(code);
        if (err == ERR_NET_WOULD_BLOCK) return ERR_BUSY;
        if (err == ERR_NET_BUFFER_TOO_SMALL) return ERR_OUT_OF_MEMORY;
        return FAILED;
    }

    bool canUseIP(const IPAddress& ip, bool forBind) const {
        if (forBind && !(ip.isValid() || ip.isWildcard())) return false;
        if (!forBind && !ip.isValid()) return false;
        IP::Type type = ip.isIPv4() ? IP::TYPE_IPV4 : IP::TYPE_IPV6;
        return !(ipType_ != IP::TYPE_ANY && !ip.isWildcard() && ipType_ != type);
    }

#if defined(_WIN32)
    Error inetOpen(Type sockType, IP::Type& ipType) {
        if (ipType > IP::TYPE_ANY || ipType < IP::TYPE_NONE) return ERR_INVALID_PARAMETER;
        if (!net_detail::ensureWinsock()) return FAILED;
        int family = ipType == IP::TYPE_IPV4 ? AF_INET : AF_INET6;
        const int protocol = sockType == TYPE_TCP ? IPPROTO_TCP : IPPROTO_UDP;
        const int type = sockType == TYPE_TCP ? SOCK_STREAM : SOCK_DGRAM;
        const DWORD flags = WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT;
        sock_ = WSASocketW(family, type, protocol, nullptr, 0, flags);
        if (sock_ == kInvalid && ipType == IP::TYPE_ANY) {
            ipType = IP::TYPE_IPV4;  // the caller learns that this is IPv4 only
            family = AF_INET;
            sock_ = WSASocketW(family, type, protocol, nullptr, 0, flags);
        }
        if (sock_ == kInvalid) return FAILED;
        ipType_ = ipType;
        family_ = Family::INET;
        if (family == AF_INET6) setIPv6OnlyEnabled(ipType != IP::TYPE_ANY);
        if (protocol == IPPROTO_UDP) setBroadcastingEnabled(false);
        isStream_ = sockType == TYPE_TCP;
        if (!isStream_) {
            BOOL off = FALSE;
            DWORD bytes = 0;
            WSAIoctl(sock_, SIO_UDP_CONNRESET, &off, sizeof off, nullptr, 0, &bytes, nullptr, nullptr);
            WSAIoctl(sock_, SIO_UDP_NETRESET, &off, sizeof off, nullptr, 0, &bytes, nullptr, nullptr);  // unsupported on wine
        }
        return OK;
    }
    Error unixOpen() { return ERR_UNAVAILABLE; }
    Error unixBind(const std::string&) { return ERR_UNAVAILABLE; }
    Error unixConnect(const std::string&) { return ERR_UNAVAILABLE; }
#elif defined(__wasi__)
    Error inetOpen(Type, IP::Type&) { return ERR_UNAVAILABLE; }
    Error unixOpen() { return ERR_UNAVAILABLE; }
    Error unixBind(const std::string&) { return ERR_UNAVAILABLE; }
    Error unixConnect(const std::string&) { return ERR_UNAVAILABLE; }
#else
    static int cloexecFlag() {
#if defined(SOCK_CLOEXEC)
        return SOCK_CLOEXEC;
#else
        return 0;
#endif
    }
    void disableSigpipe() {
#if defined(SO_NOSIGPIPE)
        int one = 1;
        setsockopt(sock_, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    }

    Error inetOpen(Type sockType, IP::Type& ipType) {
        if (ipType > IP::TYPE_ANY || ipType < IP::TYPE_NONE) return ERR_INVALID_PARAMETER;
#if defined(__OpenBSD__)
        if (ipType == IP::TYPE_ANY) ipType = IP::TYPE_IPV4;  // no dual stack on OpenBSD
#endif
        int family = ipType == IP::TYPE_IPV4 ? AF_INET : AF_INET6;
        const int protocol = sockType == TYPE_TCP ? IPPROTO_TCP : IPPROTO_UDP;
        const int type = sockType == TYPE_TCP ? SOCK_STREAM : SOCK_DGRAM;
        sock_ = ::socket(family, type | cloexecFlag(), protocol);
        if (sock_ == kInvalid && ipType == IP::TYPE_ANY) {
            ipType = IP::TYPE_IPV4;  // the caller learns that this is IPv4 only
            family = AF_INET;
            sock_ = ::socket(family, type | cloexecFlag(), protocol);
        }
        if (sock_ == kInvalid) return FAILED;
        ipType_ = ipType;
        family_ = Family::INET;
        if (family == AF_INET6) setIPv6OnlyEnabled(ipType != IP::TYPE_ANY);
        if (protocol == IPPROTO_UDP) setBroadcastingEnabled(false);
        isStream_ = sockType == TYPE_TCP;
        setCloseOnExecEnabled(true);  // platforms without SOCK_CLOEXEC
        disableSigpipe();
        return OK;
    }

    Error unixOpen() {
        sock_ = ::socket(AF_UNIX, SOCK_STREAM | cloexecFlag(), 0);
        if (sock_ == kInvalid) return FAILED;
        family_ = Family::UNIX;
        isStream_ = true;
        setCloseOnExecEnabled(true);
        disableSigpipe();
        return OK;
    }

    static socklen_t unixSetSockaddr(struct sockaddr_un* addr, const std::string& path) {
        std::memset(addr, 0, sizeof(struct sockaddr_un));
        addr->sun_family = AF_UNIX;
        // Room for the terminating NUL; embedded NULs would name another path.
        if (path.empty() || path.size() >= sizeof(addr->sun_path) || path.find('\0') != std::string::npos) return 0;
        std::memcpy(addr->sun_path, path.data(), path.size());
        return static_cast<socklen_t>(sizeof(struct sockaddr_un));
    }

    Error unixBind(const std::string& path) {
        struct sockaddr_un addr;
        const socklen_t size = unixSetSockaddr(&addr, path);
        if (size == 0) return ERR_INVALID_PARAMETER;
        struct stat st;
        if (::lstat(path.c_str(), &st) == 0) {
            if (!S_ISSOCK(st.st_mode)) return ERR_ALREADY_EXISTS;  // never remove a non-socket (or a symlink)
            // A socket file: remove it only if nobody is listening (stale).
            int probe = ::socket(AF_UNIX, SOCK_STREAM | cloexecFlag(), 0);
            if (probe >= 0) {
                int rc;
                do { rc = ::connect(probe, reinterpret_cast<struct sockaddr*>(&addr), size); } while (rc != 0 && errno == EINTR);
                ::close(probe);
                if (rc == 0) return ERR_ALREADY_IN_USE;
            }
            if (::unlink(path.c_str()) != 0) return FAILED;
        }
        if (::bind(sock_, reinterpret_cast<struct sockaddr*>(&addr), size) != 0) {
            const NetError err = classifyError(errno);
            close();  // unlinkOnClose_ is still false: nothing is deleted
            return err == ERR_NET_UNAUTHORIZED ? ERR_UNAUTHORIZED : ERR_UNAVAILABLE;
        }
        unixPath_ = path;
        unlinkOnClose_ = true;
        return OK;
    }

    Error unixConnect(const std::string& path) {
        struct sockaddr_un addr;
        const socklen_t size = unixSetSockaddr(&addr, path);
        if (size == 0) return ERR_INVALID_PARAMETER;
        if (::connect(sock_, reinterpret_cast<struct sockaddr*>(&addr), size) != 0) {
            switch (classifyError(errno)) {
                case ERR_NET_ADDRESS_INVALID_OR_UNAVAILABLE: return ERR_INVALID_PARAMETER;
                case ERR_NET_WOULD_BLOCK:
                case ERR_NET_IN_PROGRESS: return ERR_BUSY;
                case ERR_NET_UNAUTHORIZED: return ERR_UNAUTHORIZED;
                default: close(); return FAILED;
            }
        }
        unixPath_ = path;
        return OK;
    }
#endif

#if !defined(__wasi__)
    Error inetBind(const IPAddress& ip, std::uint16_t port) {
        if (!canUseIP(ip, true)) return ERR_INVALID_PARAMETER;
        struct sockaddr_storage addr;
        const size_t size = setAddrStorage(&addr, ip, port, ipType_);
        if (size == 0) return ERR_INVALID_PARAMETER;
        if (::bind(sock_, reinterpret_cast<struct sockaddr*>(&addr), static_cast<socklen_t>(size)) != 0) {
            close();
            return ERR_UNAVAILABLE;
        }
        return OK;
    }

    Error inetConnect(const IPAddress& ip, std::uint16_t port) {
        if (!canUseIP(ip, false)) return ERR_INVALID_PARAMETER;
        struct sockaddr_storage addr;
        const size_t size = setAddrStorage(&addr, ip, port, ipType_);
        if (size == 0) return ERR_INVALID_PARAMETER;
#if defined(_WIN32)
        const int rc = ::WSAConnect(sock_, reinterpret_cast<struct sockaddr*>(&addr), static_cast<int>(size), nullptr, nullptr, nullptr, nullptr);
#else
        const int rc = ::connect(sock_, reinterpret_cast<struct sockaddr*>(&addr), static_cast<socklen_t>(size));
#endif
        if (rc != 0) {
            switch (classifyError(lastErrorCode())) {
                case ERR_NET_IS_CONNECTED: {
#if defined(__APPLE__)
                    // macOS can return EISCONN after a failed retry: check SO_ERROR too.
                    int soError = 0;
                    socklen_t l = sizeof soError;
                    int r = ::getsockopt(sock_, SOL_SOCKET, SO_ERROR, &soError, &l);
                    return (r == 0 && soError == 0) ? OK : FAILED;
#else
                    return OK;
#endif
                }
                case ERR_NET_WOULD_BLOCK:
                case ERR_NET_IN_PROGRESS:
                    return ERR_BUSY;  // still connecting (EINTR included on POSIX)
                default:
                    close();
                    return FAILED;
            }
        }
        return OK;
    }

    Error changeMulticastGroup(const IPAddress& group, const std::string& ifName, bool add) {
        if (!isOpen()) return ERR_UNCONFIGURED;
        if (family_ != Family::INET) return ERR_UNAVAILABLE;
        if (!canUseIP(group, false)) return ERR_INVALID_PARAMETER;
        // Dual-stack socket + IPv4 group: use the IPv4 level.
        const IP::Type type = ipType_ == IP::TYPE_ANY && group.isIPv4() ? IP::TYPE_IPV4 : ipType_;
        const int level = type == IP::TYPE_IPV4 ? IPPROTO_IP : IPPROTO_IPV6;
        IPAddress ifIP;
        std::uint32_t ifIndex = 0;
        if (!ifName.empty()) {
            std::map<std::string, IP::InterfaceInfo> ifs;
            IP::getSingleton().getLocalInterfaces(ifs);
            auto it = ifs.find(ifName);
            if (it == ifs.end()) return ERR_INVALID_PARAMETER;
            ifIndex = static_cast<std::uint32_t>(std::strtoul(it->second.index.c_str(), nullptr, 10));
            for (const auto& a : it->second.ipAddresses) {
                if (a.isIPv4()) { ifIP = a; break; }
            }
            if (level == IPPROTO_IP && !ifIP.isValid()) return ERR_INVALID_PARAMETER;
        }
        int ret;
        if (level == IPPROTO_IP) {
            struct ip_mreq greq;
            std::memcpy(&greq.imr_multiaddr, group.getIPv4(), 4);
            if (ifIP.isValid()) std::memcpy(&greq.imr_interface, ifIP.getIPv4(), 4);
            else greq.imr_interface.s_addr = htonl(INADDR_ANY);
            ret = setsockopt(sock_, level, add ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP,
                             reinterpret_cast<const char*>(&greq), sizeof greq);
        } else {
            struct ipv6_mreq greq;
            std::memcpy(&greq.ipv6mr_multiaddr, group.getIPv6(), 16);
            greq.ipv6mr_interface = ifIndex;
            ret = setsockopt(sock_, level, add ? IPV6_ADD_MEMBERSHIP : IPV6_DROP_MEMBERSHIP,
                             reinterpret_cast<const char*>(&greq), sizeof greq);
        }
        return ret == 0 ? OK : FAILED;
    }
#else
    Error inetBind(const IPAddress&, std::uint16_t) { return ERR_UNAVAILABLE; }
    Error inetConnect(const IPAddress&, std::uint16_t) { return ERR_UNAVAILABLE; }
    Error changeMulticastGroup(const IPAddress&, const std::string&, bool) { return ERR_UNAVAILABLE; }
#endif
};

}  // namespace fm
