#pragma once
// FM Engine desktop editor — minimal loopback TCP helpers (C++20, header-only, no dependencies).
// Used by the local editor server (DesktopServer.h) and the craft app control client (CraftLauncher.h).
// Everything binds/connects to 127.0.0.1 only.

#include <cstdint>
#include <cstring>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace fm::desktop::net {

#ifdef _WIN32
using Socket = SOCKET;
inline constexpr Socket kInvalid = INVALID_SOCKET;
inline void closeSocket(Socket s) { closesocket(s); }
inline std::string lastError() { return "WSA error " + std::to_string(WSAGetLastError()); }
#else
using Socket = int;
inline constexpr Socket kInvalid = -1;
inline void closeSocket(Socket s) { ::close(s); }
inline std::string lastError() { return std::strerror(errno); }
#endif

// WSAStartup once per process (no-op elsewhere).
inline bool init(std::string& error) {
#ifdef _WIN32
    static int rc = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d); }();
    if (rc != 0) { error = "WSAStartup failed: " + std::to_string(rc); return false; }
#else
    // A peer that closes early must not kill the editor (macOS has no MSG_NOSIGNAL).
    static const bool ignored = [] { std::signal(SIGPIPE, SIG_IGN); return true; }();
    (void)ignored;
#endif
    (void)error;
    return true;
}

inline void setTimeouts(Socket s, int seconds) {
#ifdef _WIN32
    const DWORD ms = static_cast<DWORD>(seconds) * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&ms), sizeof ms);
#else
    timeval tv{seconds, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}

inline sockaddr_in loopback(uint16_t port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}

// Listening socket on 127.0.0.1:port (0 = any free port); `bound` receives the actual port.
inline Socket listenLoopback(uint16_t port, uint16_t& bound, std::string& error) {
    if (!init(error)) return kInvalid;
    Socket s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == kInvalid) { error = "socket: " + lastError(); return kInvalid; }
#ifndef _WIN32
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#endif
    sockaddr_in a = loopback(port);
    if (::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        error = "bind 127.0.0.1:" + std::to_string(port) + ": " + lastError();
        closeSocket(s);
        return kInvalid;
    }
    if (::listen(s, 64) != 0) { error = "listen: " + lastError(); closeSocket(s); return kInvalid; }
    socklen_t len = sizeof a;
    getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
    bound = ntohs(a.sin_port);
    return s;
}

// A currently free loopback port (bound and released; the caller hands it to a child process).
inline uint16_t freePort(std::string& error) {
    uint16_t port = 0;
    Socket s = listenLoopback(0, port, error);
    if (s == kInvalid) return 0;
    closeSocket(s);
    return port;
}

inline Socket connectLoopback(uint16_t port, int timeoutSeconds, std::string& error) {
    if (!init(error)) return kInvalid;
    Socket s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == kInvalid) { error = "socket: " + lastError(); return kInvalid; }
    setTimeouts(s, timeoutSeconds);
    sockaddr_in a = loopback(port);
    if (::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        error = "connect 127.0.0.1:" + std::to_string(port) + ": " + lastError();
        closeSocket(s);
        return kInvalid;
    }
    return s;
}

inline bool sendAll(Socket s, const char* data, size_t size) {
    while (size > 0) {
        const int chunk = static_cast<int>(size > (1 << 20) ? (1 << 20) : size);
#ifdef _WIN32
        const int n = ::send(s, data, chunk, 0);
#else
#ifdef MSG_NOSIGNAL
        const ssize_t n = ::send(s, data, static_cast<size_t>(chunk), MSG_NOSIGNAL);
#else
        const ssize_t n = ::send(s, data, static_cast<size_t>(chunk), 0);
#endif
#endif
        if (n <= 0) return false;
        data += n;
        size -= static_cast<size_t>(n);
    }
    return true;
}
inline bool sendAll(Socket s, const std::string& data) { return sendAll(s, data.data(), data.size()); }

// Appends up to `max` bytes; returns bytes read (0 = closed, <0 = error/timeout).
inline long recvSome(Socket s, std::string& out, size_t max = 65536) {
    char buf[65536];
    const int want = static_cast<int>(max < sizeof buf ? max : sizeof buf);
    const auto n = ::recv(s, buf, want, 0);
    if (n > 0) out.append(buf, static_cast<size_t>(n));
    return static_cast<long>(n);
}

// Reads one '\n'-terminated line (without the newline). `pending` keeps bytes after the line.
inline bool recvLine(Socket s, std::string& pending, std::string& line, size_t limit) {
    for (;;) {
        const size_t nl = pending.find('\n');
        if (nl != std::string::npos) {
            line = pending.substr(0, nl);
            pending.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            return true;
        }
        if (pending.size() > limit) return false;
        if (recvSome(s, pending) <= 0) return false;
    }
}

}  // namespace fm::desktop::net
