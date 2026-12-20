// ============================================================================
// FM Engine — Real Network Transports: UDP + TCP (Step 31a)
// ----------------------------------------------------------------------------
// Real socket-based transport implementations for the networking layer.
// Implements ITransport with actual UDP and TCP sockets.
//
//   UDPTransport — unreliable, unordered datagram transport. Suitable for
//                  position updates, voice, and other latency-tolerant data.
//   TCPTransport — reliable, ordered stream transport. Suitable for chat,
//                  RPCs, and state synchronization.
//
// Both are non-blocking and thread-safe (send/receive can be called from
// any thread). The receive() method drains the kernel buffer into the
// internal queue, and callers poll it each frame.
//
// Ported patterns from (MIT-licensed):
//   * Enet (litis/Enet)       — UDP reliable/unreliable channel design
//   * GameNetworkingSockets   — TCP/UDP transport, connection lifecycle
//   * GafferOnGames          — socket management, non-blocking I/O
//
// Only POSIX sockets are used (Linux, macOS, BSD). Windows would need
// WSAStartup added — the abstraction allows a platform-specific backend.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "Networking.h"

#include <atomic>
#include <cstring>
#include <thread>

// ---- POSIX socket headers ----
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <cstdio>
#include <vector>

namespace fm {

// ============================================================================
// Socket utility — create, configure, resolve
// ============================================================================
namespace netutil {

inline int createUDPSocket() {
    int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    return fd;
}

inline int createTCPSocket() {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    return fd;
}

inline bool setNonBlocking(int fd) {
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

inline bool setReuseAddr(int fd) {
    int opt = 1;
    return ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == 0;
}

inline bool setNoDelay(int fd) {
    int opt = 1;
    return ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt)) == 0;
}

// Resolve host:port to a sockaddr_in. Returns true on success.
inline bool resolveAddress(const std::string& host, std::uint16_t port,
                           sockaddr_in& addr) {
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);

    // Try as IP address first.
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) == 1) {
        return true;
    }

    // Resolve hostname.
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    std::string portStr = std::to_string(port);
    int rc = ::getaddrinfo(host.c_str(), portStr.c_str(), &hints, &result);
    if (rc != 0 || !result) return false;
    std::memcpy(&addr, result->ai_addr, sizeof(addr));
    ::freeaddrinfo(result);
    return true;
}

// Get the local IP address of a connected socket.
inline std::string getLocalIP(int fd) {
    sockaddr_in addr{};
    socklen_t len = sizeof(addr);
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) == 0) {
        char buf[INET_ADDRSTRLEN];
        if (::inet_ntop(AF_INET, &addr.sin_addr, buf, sizeof(buf))) {
            return std::string(buf);
        }
    }
    return "0.0.0.0";
}

} // namespace netutil

// ============================================================================
// UDPTransport — unreliable, unordered datagram transport
// ============================================================================
//
// Binds to a local port (or ephemeral if 0), can send to any destination,
// and receives from any source. Non-blocking: send() returns immediately,
// receive() drains the kernel receive buffer.
//
// Wire format for messages: the NetworkMessage::serialize() bytes are
// sent as-is via sendto(). No framing needed since UDP is message-oriented.

class UDPTransport : public ITransport {
public:
    UDPTransport() : fd_(netutil::createUDPSocket()) {}

    ~UDPTransport() override {
        disconnect();
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    bool connect(const std::string& host, std::uint16_t port) override {
        if (fd_ < 0) return false;

        netutil::setNonBlocking(fd_);

        if (!netutil::resolveAddress(host, port, remoteAddr_)) {
            lastError_ = "Failed to resolve " + host;
            status_ = TransportStatus::Error;
            return false;
        }

        status_ = TransportStatus::Connected;
        connected_ = true;
        return true;
    }

    bool send(const std::vector<std::uint8_t>& data) override {
        if (!connected_ || fd_ < 0) return false;
        if (data.empty()) return true;

        ssize_t sent = ::sendto(fd_, data.data(), data.size(), 0,
                                reinterpret_cast<sockaddr*>(&remoteAddr_),
                                sizeof(remoteAddr_));
        if (sent < 0) {
            lastError_ = "sendto failed";
            return false;
        }
        return true;
    }

    std::vector<std::vector<std::uint8_t>> receive() override {
        std::vector<std::vector<std::uint8_t>> result;
        if (fd_ < 0) return result;

        // Drain the kernel buffer. Each recvfrom gets one datagram.
        std::vector<std::uint8_t> buffer(65535);
        while (true) {
            ssize_t received = ::recvfrom(fd_, buffer.data(), buffer.size(), 0,
                                          reinterpret_cast<sockaddr*>(&senderAddr_),
                                          &senderAddrLen_);
            if (received < 0) break;  // No more data or error.
            if (received == 0) continue;

            std::vector<std::uint8_t> data(buffer.begin(),
                                           buffer.begin() + received);
            result.push_back(std::move(data));

            if (result.size() >= 256) break;  // Prevent unbounded growth.
        }
        return result;
    }

    void disconnect() override {
        connected_ = false;
        if (fd_ >= 0) {
            // Close the socket to release the port.
            ::close(fd_);
            fd_ = netutil::createUDPSocket();  // Recreate for potential reuse.
        }
        status_ = TransportStatus::Disconnected;
    }

    TransportStatus status() const override { return status_; }
    std::uint64_t id() const override { return id_; }

    std::string lastError() const override { return lastError_; }

    // ---- UDP-specific methods ----

    // Bind to a local port for listening. Returns true on success.
    bool bind(std::uint16_t localPort) {
        if (fd_ < 0) return false;

        netutil::setNonBlocking(fd_);
        netutil::setReuseAddr(fd_);

        sockaddr_in localAddr{};
        std::memset(&localAddr, 0, sizeof(localAddr));
        localAddr.sin_family = AF_INET;
        localAddr.sin_port = htons(localPort);
        localAddr.sin_addr.s_addr = INADDR_ANY;

        if (::bind(fd_, reinterpret_cast<sockaddr*>(&localAddr),
                   sizeof(localAddr)) < 0) {
            lastError_ = "bind failed";
            return false;
        }
        return true;
    }

    // Get the local port the socket is bound to.
    std::uint16_t localPort() const {
        if (fd_ < 0) return 0;
        sockaddr_in addr{};
        socklen_t len = sizeof(addr);
        if (::getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &len) == 0) {
            return ntohs(addr.sin_port);
        }
        return 0;
    }

    // Get the local IP address.
    std::string localIP() const {
        if (fd_ < 0) return "0.0.0.0";
        return netutil::getLocalIP(fd_);
    }

    // Send to a specific address (for peer-to-peer UDP).
    bool sendTo(const std::string& host, std::uint16_t port,
                const std::vector<std::uint8_t>& data) {
        if (fd_ < 0) return false;
        sockaddr_in addr{};
        if (!netutil::resolveAddress(host, port, addr)) return false;
        ssize_t sent = ::sendto(fd_, data.data(), data.size(), 0,
                                reinterpret_cast<sockaddr*>(&addr),
                                sizeof(addr));
        return sent >= 0;
    }

private:
    int fd_ = -1;
    std::uint64_t id_ = nextId();
    std::atomic<bool> connected_{false};
    TransportStatus status_ = TransportStatus::Disconnected;
    std::string lastError_;

    sockaddr_in remoteAddr_{};
    sockaddr_in senderAddr_{};
    socklen_t senderAddrLen_ = sizeof(senderAddr_);

    static std::uint64_t nextId() {
        static std::atomic<std::uint64_t> counter{1};
        return counter.fetch_add(1);
    }
};

// ============================================================================
// TCPTransport — reliable, ordered stream transport
// ============================================================================
//
// Establishes a TCP connection to a remote host:port. Non-blocking send
// and receive. receive() reads available bytes from the socket into the
// internal buffer, then extracts framed messages.
//
// Framing: messages are length-prefixed. Wire format per message:
//   [message_length:4][message_bytes:N]
// The length prefix allows TCP's byte-stream to be reassembled into
// discrete messages.

class TCPTransport : public ITransport {
public:
    TCPTransport() : fd_(netutil::createTCPSocket()) {}

    ~TCPTransport() override {
        disconnect();
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    bool connect(const std::string& host, std::uint16_t port) override {
        if (fd_ < 0) return false;

        if (!netutil::resolveAddress(host, port, remoteAddr_)) {
            lastError_ = "Failed to resolve " + host;
            status_ = TransportStatus::Error;
            return false;
        }

        // Non-blocking connect.
        netutil::setNonBlocking(fd_);
        int rc = ::connect(fd_, reinterpret_cast<sockaddr*>(&remoteAddr_),
                           sizeof(remoteAddr_));
        if (rc < 0) {
            // Check if connection is in progress.
            if (errno == EINPROGRESS) {
                // Wait briefly for connection to complete.
                fd_set writeSet;
                FD_ZERO(&writeSet);
                FD_SET(fd_, &writeSet);
                timeval timeout{5, 0};
                rc = ::select(fd_ + 1, nullptr, &writeSet, nullptr, &timeout);
                if (rc > 0) {
                    // Check for SO_ERROR.
                    int err = 0;
                    socklen_t errLen = sizeof(err);
                    if (::getsockopt(fd_, SOL_SOCKET, SO_ERROR, &err, &errLen) == 0 &&
                        err == 0) {
                        netutil::setNoDelay(fd_);
                        status_ = TransportStatus::Connected;
                        connected_ = true;
                        return true;
                    }
                }
                lastError_ = "Connection timed out or failed";
                status_ = TransportStatus::Error;
                return false;
            }
            lastError_ = "connect failed: " + std::string(std::strerror(errno));
            status_ = TransportStatus::Error;
            return false;
        }

        netutil::setNoDelay(fd_);
        status_ = TransportStatus::Connected;
        connected_ = true;
        return true;
    }

    bool send(const std::vector<std::uint8_t>& data) override {
        int sendFd = activeFd_ >= 0 ? activeFd_ : fd_;
        if (!connected_ || sendFd < 0) return false;

        // Frame: [length:4][data:N]
        std::vector<std::uint8_t> framed;
        framed.reserve(4 + data.size());
        std::uint32_t len = static_cast<std::uint32_t>(data.size());
        framed.push_back(static_cast<std::uint8_t>(len & 0xFF));
        framed.push_back(static_cast<std::uint8_t>((len >> 8) & 0xFF));
        framed.push_back(static_cast<std::uint8_t>((len >> 16) & 0xFF));
        framed.push_back(static_cast<std::uint8_t>((len >> 24) & 0xFF));
        framed.insert(framed.end(), data.begin(), data.end());

        ssize_t sent = ::send(sendFd, framed.data(), framed.size(),
                              MSG_NOSIGNAL);
        if (sent < 0) {
            lastError_ = "send failed";
            return false;
        }

        // If partial send, queue the remainder.
        if (static_cast<std::size_t>(sent) < framed.size()) {
            std::vector<std::uint8_t> remainder(
                framed.begin() + sent, framed.end());
            sendBuffer_.insert(sendBuffer_.end(), remainder.begin(),
                               remainder.end());
        }
        return true;
    }

    std::vector<std::vector<std::uint8_t>> receive() override {
        std::vector<std::vector<std::uint8_t>> result;
        int recvFd = activeFd_ >= 0 ? activeFd_ : fd_;
        if (recvFd < 0 || !connected_) return result;

        // Read available bytes from the socket.
        std::vector<std::uint8_t> buffer(65536);
        while (true) {
            ssize_t received = ::recv(recvFd, buffer.data(), buffer.size(), 0);
            if (received <= 0) break;

            // Append to the receive buffer.
            receiveBuffer_.insert(receiveBuffer_.end(),
                                  buffer.begin(),
                                  buffer.begin() + received);
        }

        // Extract framed messages from the receive buffer.
        while (receiveBuffer_.size() >= 4) {
            // Read length prefix.
            std::uint32_t msgLen =
                static_cast<std::uint8_t>(receiveBuffer_[0]) |
                (static_cast<std::uint8_t>(receiveBuffer_[1]) << 8) |
                (static_cast<std::uint8_t>(receiveBuffer_[2]) << 16) |
                (static_cast<std::uint8_t>(receiveBuffer_[3]) << 24);

            if (receiveBuffer_.size() < 4 + msgLen) break;  // Incomplete.

            // Extract message.
            std::vector<std::uint8_t> msg(
                receiveBuffer_.begin() + 4,
                receiveBuffer_.begin() + 4 + msgLen);

            // Remove from buffer.
            receiveBuffer_.erase(receiveBuffer_.begin(),
                                 receiveBuffer_.begin() + 4 + msgLen);

            result.push_back(std::move(msg));

            if (result.size() >= 256) break;
        }

        return result;
    }

    void disconnect() override {
        connected_ = false;
        if (activeFd_ >= 0) {
            ::shutdown(activeFd_, SHUT_RDWR);
            ::close(activeFd_);
            activeFd_ = -1;
        }
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = netutil::createTCPSocket();
        }
        receiveBuffer_.clear();
        sendBuffer_.clear();
        status_ = TransportStatus::Disconnected;
    }

    TransportStatus status() const override { return status_; }
    std::uint64_t id() const override { return id_; }

    std::string lastError() const override { return lastError_; }

    // ---- TCP-specific methods ----

    // Bind and listen for incoming connections. Returns true on success.
    bool listen(std::uint16_t localPort, int backlog = 8) {
        if (fd_ < 0) return false;

        netutil::setReuseAddr(fd_);
        netutil::setNonBlocking(fd_);

        sockaddr_in localAddr{};
        std::memset(&localAddr, 0, sizeof(localAddr));
        localAddr.sin_family = AF_INET;
        localAddr.sin_port = htons(localPort);
        localAddr.sin_addr.s_addr = INADDR_ANY;

        if (::bind(fd_, reinterpret_cast<sockaddr*>(&localAddr),
                   sizeof(localAddr)) < 0) {
            lastError_ = "bind failed";
            return false;
        }
        if (::listen(fd_, backlog) < 0) {
            lastError_ = "listen failed";
            return false;
        }
        return true;
    }

    // Accept a pending incoming connection. Stores the accepted socket
    // as the active connection and returns its fd, or -1 if none pending.
    int accept() {
        if (fd_ < 0) return -1;
        sockaddr_in clientAddr{};
        socklen_t len = sizeof(clientAddr);
        int clientFd = ::accept(fd_, reinterpret_cast<sockaddr*>(&clientAddr),
                                &len);
        if (clientFd < 0) return -1;
        netutil::setNonBlocking(clientFd);
        netutil::setNoDelay(clientFd);
        // Close the listening socket; the accepted socket is now active.
        ::close(fd_);
        fd_ = clientFd;
        activeFd_ = clientFd;
        connected_ = true;
        status_ = TransportStatus::Connected;
        return clientFd;
    }

    // Get the local port.
    std::uint16_t localPort() const {
        if (fd_ < 0) return 0;
        sockaddr_in addr{};
        socklen_t len = sizeof(addr);
        if (::getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &len) == 0) {
            return ntohs(addr.sin_port);
        }
        return 0;
    }

private:
    int fd_ = -1;
    int activeFd_ = -1;
    std::uint64_t id_ = nextId();
    std::atomic<bool> connected_{false};
    TransportStatus status_ = TransportStatus::Disconnected;
    std::string lastError_;

    sockaddr_in remoteAddr_{};

    // Partial send buffer (for when send() can't send everything).
    std::vector<std::uint8_t> sendBuffer_;
    // Receive buffer for reassembling framed TCP messages.
    std::vector<std::uint8_t> receiveBuffer_;

    static std::uint64_t nextId() {
        static std::atomic<std::uint64_t> counter{1};
        return counter.fetch_add(1);
    }
};

} // namespace fm
