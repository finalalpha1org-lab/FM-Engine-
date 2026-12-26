// ============================================================================
// FM Engine — IPAddress / IP / NetSocket / SyslogLogger test
// (Godot drivers/unix net_socket + ip + syslog, core/io ip_address + ip)
// ----------------------------------------------------------------------------
// Everything runs for real on loopback: TCP v4/v6/dual-stack, UDP, Unix-domain
// sockets, EINTR, SIGPIPE, close-on-exec, multicast options and the resolver
// thread. The IPv6/IPv4 parser is fuzz-compared with glibc inet_pton.
// ============================================================================
#include "engine/core/IPAddress.h"
#include "engine/core/IP.h"
#include "engine/core/NetSocket.h"
#include "engine/core/SyslogLogger.h"

#include <arpa/inet.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s (line %d)\n", std::string(m).c_str(), __LINE__); std::fflush(stdout); } } while (0)

using fm::IP;
using fm::IPAddress;
using fm::NetSocket;
using Clock = std::chrono::steady_clock;

// Containers and some CI hosts have no IPv6 loopback; skip (not fail) the
// cases that need ::1 there. Probed with the raw API, independent of NetSocket.
static bool probeIPv6Loopback() {
    int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
    if (fd < 0) return false;
    sockaddr_in6 a{};
    a.sin6_family = AF_INET6;
    a.sin6_addr = in6addr_loopback;
    const bool ok = ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
    ::close(fd);
    return ok;
}
static const bool gHaveV6 = probeIPv6Loopback();
static int gSkipped = 0;

static long msSince(Clock::time_point t) {
    return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count());
}

// ---------------------------------------------------------------------------
// IPAddress
// ---------------------------------------------------------------------------
static std::string hex16(const IPAddress& a) {
    std::string s;
    char b[3];
    for (int i = 0; i < 16; ++i) { std::snprintf(b, sizeof b, "%02x", a.getIPv6()[i]); s += b; }
    return s;
}

static void testIPAddress() {
    // Godot storage: IPv4 is ::ffff:a.b.c.d
    IPAddress v4("192.168.1.20");
    CHECK(v4.isValid() && v4.isIPv4() && !v4.isWildcard(), "v4 valid");
    CHECK(hex16(v4) == "00000000000000000000ffffc0a80114", "v4 stored mapped: " + hex16(v4));
    CHECK(v4.toString() == "192.168.1.20", "v4 toString");
    CHECK(v4.getIPv4()[0] == 192 && v4.getIPv4()[3] == 20, "getIPv4 bytes");
    CHECK(v4.toRFC5952String() == "::ffff:192.168.1.20", "v4 rfc5952");

    IPAddress lo6("::1");
    CHECK(lo6.isValid() && !lo6.isIPv4(), "::1 valid v6");
    CHECK(hex16(lo6) == "00000000000000000000000000000001", "::1 network order: " + hex16(lo6));
    CHECK(lo6.toString() == "0:0:0:0:0:0:0:1", "Godot v6 text (no shortening): " + lo6.toString());
    CHECK(lo6.toRFC5952String() == "::1", "rfc5952 ::1");

    IPAddress doc("2001:DB8:0:0:1:0:0:1");
    CHECK(doc.isValid() && doc.toString() == "2001:db8:0:0:1:0:0:1", "upper-case hex, lower-case out: " + doc.toString());
    CHECK(doc.toRFC5952String() == "2001:db8::1:0:0:1", "rfc5952 first longest run: " + doc.toRFC5952String());
    CHECK(IPAddress("2001:db8:0:1:1:1:1:1").toRFC5952String() == "2001:db8:0:1:1:1:1:1", "rfc5952 single zero group kept");
    CHECK(IPAddress("2001:0:0:1:0:0:0:1").toRFC5952String() == "2001:0:0:1::1", "rfc5952 longest run wins");
    CHECK(IPAddress("::").isValid() && IPAddress("::").toRFC5952String() == "::", "::");
    CHECK(IPAddress("1::").toString() == "1:0:0:0:0:0:0:0", "1::");
    CHECK(IPAddress("1:2:3:4:5:6:7::").toString() == "1:2:3:4:5:6:7:0", "7 groups + ::");
    CHECK(IPAddress("::2:3:4:5:6:7:8").toString() == "0:2:3:4:5:6:7:8", ":: + 7 groups");

    IPAddress mapped("::ffff:127.0.0.1");
    CHECK(mapped.isValid() && mapped.isIPv4() && mapped.toString() == "127.0.0.1", "mapped text");
    CHECK(mapped == IPAddress("127.0.0.1"), "mapped == plain v4");
    CHECK(IPAddress("0:0:0:0:0:FFFF:10.0.0.1") == IPAddress("10.0.0.1"), "long mapped form");

    // wildcard and invalid semantics (Godot)
    IPAddress any("*");
    CHECK(any.isWildcard() && !any.isValid() && any.toString() == "*", "wildcard");
    CHECK(IPAddress("0.0.0.0").isValid() && !IPAddress("0.0.0.0").isWildcard(), "0.0.0.0 is an address");
    CHECK(IPAddress() != IPAddress(), "invalid != invalid (Godot)");
    CHECK(!(IPAddress("x") == IPAddress("x")), "invalid never equal");

    // constructors
    CHECK(IPAddress(10, 1, 2, 3) == IPAddress("10.1.2.3"), "ctor v4");
    CHECK(IPAddress(0x20010db8u, 0, 0, 1, true) == IPAddress("2001:db8::1"), "ctor v6 big-endian words");
    std::uint8_t raw[4] = {1, 2, 3, 4};
    IPAddress s4;
    s4.setIPv4(raw);
    CHECK(s4.toString() == "1.2.3.4" && s4.isIPv4(), "setIPv4");
    s4.setIPv6(IPAddress("fe80::1").getIPv6());
    CHECK(s4.toRFC5952String() == "fe80::1" && !s4.isIPv4(), "setIPv6");

    // rejected
    const char* bad[] = {"1::2::3", ":1", "1:", "1:2:3:4:5:6:7:8:9", "1:2:3:4:5:6:7:8::", "12345::", "g::", "0x1::",
                         " 1::", "1::ffff:1.2.3.4", "::fffe:1.2.3.4", "::ffff:1.2.3", "1.2.3", "1.2.3.4.5", "256.0.0.1",
                         "01.2.3.4", "1.2.3.04", "00.0.0.0", "1..2.3", "", "1.2.3.4 ", "fe80::1%eth0", ":::",
                         "1:2:3:4:5:6:7", "::ffff:1.2.3.4.5", "1.2.3.-4", "+1.2.3.4", "1:2:3:4:5:6:7::8",
                         "0:0:0:0:0:ffff::1.2.3.4", "0:0:0:0:ffff::1.2.3.4", "::0:0:0:0:0:ffff:1.2.3.4"};
    for (const char* b : bad) {
        CHECK(!IPAddress(b).isValid(), std::string("rejected: '") + b + "'");
        CHECK(!IPAddress::isValidIPAddress(b), std::string("isValidIPAddress rejects: '") + b + "'");
    }
    CHECK(IPAddress::isValidIPAddress("0.0.0.0") && IPAddress::isValidIPAddress("ffff::") &&
              !IPAddress::isValidIPAddress("*"), "isValidIPAddress");

    // hash
    std::unordered_set<IPAddress, IPAddress::Hash> set{IPAddress("10.0.0.1"), IPAddress("::ffff:10.0.0.1"), IPAddress("::1")};
    CHECK(set.size() == 2, "unordered_set with IPAddress::Hash");
    IPAddress::Hash h;
    CHECK(h(IPAddress("10.0.0.1")) == h(IPAddress("::ffff:10.0.0.1")) && h(IPAddress("10.0.0.1")) != h(IPAddress("10.0.0.2")),
          "hash");
}

// Fuzz against glibc inet_pton (an independent, open-source parser).
static void testIPAddressVsInetPton() {
    std::mt19937 rng(20261204);
    const std::string alphabet = "0123456789abcdefABCDEF:.:.:fF0";
    const char* seeds[] = {"::1", "2001:db8::1", "::ffff:1.2.3.4", "1:2:3:4:5:6:7:8", "fe80::abcd:1",
                           "0:0:0:0:0:ffff:255.255.255.255", "1.2.3.4", "255.255.255.255", "10.0.0.1", "::"};
    int compared = 0, mismatches = 0;
    std::string firstMismatch;
    for (int iter = 0; iter < 200000; ++iter) {
        std::string s;
        if (iter % 2 == 0) {
            int len = 1 + static_cast<int>(rng() % 24);
            for (int i = 0; i < len; ++i) s += alphabet[rng() % alphabet.size()];
        } else {
            s = seeds[rng() % (sizeof seeds / sizeof *seeds)];
            int edits = 1 + static_cast<int>(rng() % 3);
            for (int e = 0; e < edits && !s.empty(); ++e) {
                std::size_t pos = rng() % s.size();
                switch (rng() % 3) {
                    case 0: s[pos] = alphabet[rng() % alphabet.size()]; break;
                    case 1: s.insert(s.begin() + static_cast<long>(pos), alphabet[rng() % alphabet.size()]); break;
                    default: s.erase(pos, 1); break;
                }
            }
        }
        IPAddress ours(s);
        unsigned char ref[16] = {0};
        bool refOk;
        bool hasColon = s.find(':') != std::string::npos;
        if (hasColon) {
            refOk = inet_pton(AF_INET6, s.c_str(), ref) == 1;
        } else {
            unsigned char r4[4];
            refOk = inet_pton(AF_INET, s.c_str(), r4) == 1;
            if (refOk) { ref[10] = ref[11] = 0xff; std::memcpy(ref + 12, r4, 4); }
        }
        bool hasDot = s.find('.') != std::string::npos;
        bool mismatch;
        if (hasColon && hasDot) {
            // Godot only accepts the ::ffff: mapped form; glibc also accepts the
            // deprecated IPv4-compatible / embedded forms. Ours must be a subset.
            mismatch = ours.isValid() && (!refOk || std::memcmp(ref, ours.getIPv6(), 16) != 0);
        } else {
            mismatch = ours.isValid() != refOk || (refOk && std::memcmp(ref, ours.getIPv6(), 16) != 0);
        }
        ++compared;
        if (mismatch) {
            ++mismatches;
            if (firstMismatch.empty()) firstMismatch = "'" + s + "' ours=" + (ours.isValid() ? "ok" : "bad") + " ref=" + (refOk ? "ok" : "bad");
        }
        // Round trip of every accepted address through both text forms.
        if (ours.isValid()) {
            if (!(IPAddress(ours.toString()) == ours) || !(IPAddress(ours.toRFC5952String()) == ours)) {
                ++mismatches;
                if (firstMismatch.empty()) firstMismatch = "round trip of '" + s + "'";
            }
            char txt[64];
            static const unsigned char zero12[12] = {0};
            // glibc prints ::/96 addresses in the deprecated IPv4-compatible
            // form ("::0.9.0.1"); RFC 5952 text is "::9:1". Compare the rest.
            const bool v4compat = std::memcmp(ours.getIPv6(), zero12, 12) == 0;
            if (!ours.isIPv4() && !v4compat &&
                (!inet_ntop(AF_INET6, ours.getIPv6(), txt, sizeof txt) || ours.toRFC5952String() != txt)) {
                ++mismatches;
                if (firstMismatch.empty()) firstMismatch = "rfc5952 '" + ours.toRFC5952String() + "' vs inet_ntop '" + txt + "'";
            }
        }
    }
    CHECK(mismatches == 0, std::to_string(compared) + " strings vs inet_pton/inet_ntop, " + std::to_string(mismatches) +
                               " mismatches; first: " + firstMismatch);
}

// ---------------------------------------------------------------------------
// IP resolver
// ---------------------------------------------------------------------------
struct FakeBackend : IP::Backend {
    mutable std::mutex m;
    mutable std::condition_variable cv;
    mutable bool gate = true;   // true: resolve immediately
    mutable int calls = 0;
    mutable int inside = 0;
    void resolveHostname(std::vector<IPAddress>& out, const std::string& host, IP::Type) const override {
        std::unique_lock<std::mutex> l(m);
        ++calls;
        ++inside;
        cv.notify_all();
        cv.wait(l, [this] { return gate; });
        --inside;
        if (host == "a.test") out.push_back(IPAddress("1.1.1.1"));
        else if (host == "b.test") out.push_back(IPAddress("2.2.2.2"));
        else if (host == "multi.test") { out.push_back(IPAddress("3.3.3.3")); out.push_back(IPAddress("::3")); }
    }
    void getLocalInterfaces(std::map<std::string, IP::InterfaceInfo>& out) const override {
        IP::InterfaceInfo i;
        i.name = "fake0";
        i.index = "7";
        i.ipAddresses = {IPAddress("10.9.8.7")};
        out["fake0"] = i;
    }
    void close() const { std::lock_guard<std::mutex> l(m); gate = false; }
    // Notify under the lock: once it is released the resolver may finish and
    // ~IP may delete this backend (the "destroy during lookup" case).
    void open() const { std::lock_guard<std::mutex> l(m); gate = true; cv.notify_all(); }
    void waitInside() const { std::unique_lock<std::mutex> l(m); cv.wait(l, [this] { return inside > 0; }); }
};

template <class F>
static bool waitFor(F f, int ms = 3000) {
    auto t = Clock::now();
    while (!f()) {
        if (msSince(t) > ms) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

static void testResolver() {
    // Platform backend: numeric + /etc/hosts.
    {
        IP& ip = IP::getSingleton();
        CHECK(ip.resolveHostname("127.0.0.1") == IPAddress("127.0.0.1"), "numeric v4 resolves to itself");
        CHECK(ip.resolveHostname("::1", IP::TYPE_IPV6) == IPAddress("::1"), "numeric v6");
        IPAddress lh = ip.resolveHostname("localhost", IP::TYPE_IPV4);
        CHECK(lh == IPAddress("127.0.0.1"), "localhost v4: " + lh.toString());
        CHECK(!ip.resolveHostname(std::string("localhost\0.evil.example", 23)).isValid(), "embedded NUL rejected");
        CHECK(!ip.resolveHostname(std::string(300, 'a')).isValid(), "over-long hostname rejected");
        CHECK(!ip.resolveHostname("").isValid(), "empty hostname");
        IP::ResolverID id = ip.resolveHostnameQueueItem("localhost", IP::TYPE_IPV4);
        CHECK(id != IP::RESOLVER_INVALID_ID, "queue localhost");
        CHECK(waitFor([&] { return ip.getResolveItemStatus(id) == IP::RESOLVER_STATUS_DONE; }), "async localhost done");
        CHECK(ip.getResolveItemAddress(id) == IPAddress("127.0.0.1"), "async address");
        ip.eraseResolveItem(id);
        CHECK(ip.getResolveItemStatus(id) == IP::RESOLVER_STATUS_NONE, "erased");

        std::map<std::string, IP::InterfaceInfo> ifs;
        ip.getLocalInterfaces(ifs);
        bool loopback = false;
        for (auto& kv : ifs)
            for (auto& a : kv.second.ipAddresses)
                if (a == IPAddress("127.0.0.1")) loopback = kv.second.index != "0" && !kv.second.index.empty();
        CHECK(loopback, "interfaces include 127.0.0.1 with an index");
        auto all = ip.getLocalAddresses();
        CHECK(std::find(all.begin(), all.end(), IPAddress("127.0.0.1")) != all.end(), "getLocalAddresses");
    }
    // Fake backend: cache, queue, slot exhaustion, ABA.
    {
        auto* fb = new FakeBackend();
        IP ip{std::unique_ptr<IP::Backend>(fb)};
        auto list = ip.resolveHostnameAddresses("multi.test");
        CHECK(list.size() == 2 && list[0] == "3.3.3.3" && list[1] == "0:0:0:0:0:0:0:3", "address list order");
        int calls = fb->calls;
        CHECK(ip.resolveHostname("multi.test") == IPAddress("3.3.3.3") && fb->calls == calls, "sync answer cached");
        IP::ResolverID cached = ip.resolveHostnameQueueItem("multi.test");
        CHECK(ip.getResolveItemStatus(cached) == IP::RESOLVER_STATUS_DONE && fb->calls == calls, "queue served from cache");
        CHECK(ip.getResolveItemAddresses(cached).size() == 2, "queued addresses");
        ip.eraseResolveItem(cached);
        ip.clearCache("multi.test");
        ip.resolveHostname("multi.test");
        CHECK(fb->calls == calls + 1, "clearCache(host)");
        IP::ResolverID miss = ip.resolveHostnameQueueItem("nothing.test");
        CHECK(waitFor([&] { return ip.getResolveItemStatus(miss) == IP::RESOLVER_STATUS_ERROR; }), "empty answer -> ERROR");
        CHECK(!ip.getResolveItemAddress(miss).isValid() && ip.getResolveItemAddresses(miss).empty(), "no address for ERROR");
        ip.eraseResolveItem(miss);
        CHECK(ip.getResolveItemStatus(-1) == IP::RESOLVER_STATUS_NONE && ip.getResolveItemStatus(256) == IP::RESOLVER_STATUS_NONE,
              "out of range ids");

        // ABA: erase + reuse a slot while its old lookup is in flight.
        fb->close();
        IP::ResolverID a = ip.resolveHostnameQueueItem("a.test");
        fb->waitInside();  // the thread is resolving a.test now
        ip.eraseResolveItem(a);
        IP::ResolverID b = ip.resolveHostnameQueueItem("b.test");
        CHECK(a == b, "slot reused (" + std::to_string(a) + "," + std::to_string(b) + ")");
        fb->open();
        CHECK(waitFor([&] { return ip.getResolveItemStatus(b) == IP::RESOLVER_STATUS_DONE; }), "b resolved");
        CHECK(ip.getResolveItemAddress(b) == IPAddress("2.2.2.2"),
              "reused slot holds b.test's answer, not a.test's: " + ip.getResolveItemAddress(b).toString());
        ip.eraseResolveItem(b);

        // Exhaust the 256 slots.
        fb->close();
        std::vector<IP::ResolverID> ids;
        for (int i = 0; i < 300; ++i) {
            IP::ResolverID id = ip.resolveHostnameQueueItem("slow" + std::to_string(i) + ".test");
            if (id == IP::RESOLVER_INVALID_ID) break;
            ids.push_back(id);
        }
        CHECK(ids.size() == 256, "256 resolver slots: " + std::to_string(ids.size()));
        fb->open();
        CHECK(waitFor([&] {
                  for (auto id : ids) if (ip.getResolveItemStatus(id) == IP::RESOLVER_STATUS_WAITING) return false;
                  return true;
              }), "all slots finish");
        for (auto id : ids) ip.eraseResolveItem(id);
        std::map<std::string, IP::InterfaceInfo> ifs;
        ip.getLocalInterfaces(ifs);
        CHECK(ifs.count("fake0") && ip.getLocalAddresses().size() == 1, "backend interfaces");
    }
    // Destroying IP while a lookup blocks: joins cleanly (TSan/ASan checked).
    {
        auto* fb = new FakeBackend();
        fb->close();
        auto ip = std::make_unique<IP>(std::unique_ptr<IP::Backend>(fb));
        ip->resolveHostnameQueueItem("a.test");
        fb->waitInside();
        std::thread opener([fb] { std::this_thread::sleep_for(std::chrono::milliseconds(50)); fb->open(); });
        ip.reset();  // waits for the in-flight lookup, then deletes the backend
        opener.join();
        CHECK(true, "destroy during lookup");
    }
    // No thread: queue resolves inline.
    {
        IP ip{std::unique_ptr<IP::Backend>(new FakeBackend()), false};
        IP::ResolverID id = ip.resolveHostnameQueueItem("a.test");
        CHECK(ip.getResolveItemStatus(id) == IP::RESOLVER_STATUS_DONE && ip.getResolveItemAddress(id) == IPAddress("1.1.1.1"),
              "inline resolve without thread");
    }
}

// ---------------------------------------------------------------------------
// NetSocket helpers
// ---------------------------------------------------------------------------
static std::uint16_t boundPort(NetSocket& s) {
    NetSocket::Address a;
    return s.getSocketAddress(&a) == fm::OK ? a.port() : 0;
}

static bool connectNonBlocking(NetSocket& c, const NetSocket::Address& to) {
    c.setBlockingEnabled(false);
    for (int i = 0; i < 200; ++i) {
        fm::Error e = c.connectToHost(to);
        if (e == fm::OK) return true;
        if (e != fm::ERR_BUSY) return false;
        c.poll(NetSocket::POLL_TYPE_OUT, 10);
    }
    return false;
}

static bool sendAll(NetSocket& s, const std::string& data) {
    int sent = 0;
    return s.send(reinterpret_cast<const std::uint8_t*>(data.data()), static_cast<int>(data.size()), sent) == fm::OK &&
           sent == static_cast<int>(data.size());
}

static std::string recvSome(NetSocket& s, int timeoutMs = 2000) {
    if (s.poll(NetSocket::POLL_TYPE_IN, timeoutMs) != fm::OK) return "<timeout>";
    std::uint8_t buf[256];
    int n = 0;
    if (s.recv(buf, sizeof buf, n) != fm::OK) return "<error>";
    return std::string(reinterpret_cast<char*>(buf), static_cast<std::size_t>(n));
}

// One TCP round trip: server bound to `bindIP`, client of `clientType` connects to `target`.
static void tcpRoundTrip(IP::Type serverType, const IPAddress& bindIP, IP::Type clientType, const IPAddress& target,
                         const std::string& label, bool expectPeerV4) {
    NetSocket srv;
    IP::Type st = serverType;
    CHECK(srv.open(NetSocket::TYPE_TCP, st) == fm::OK, label + ": server open");
    srv.setReuseAddressEnabled(true);
    CHECK(srv.bind(NetSocket::Address(bindIP, 0)) == fm::OK, label + ": bind");
    CHECK(srv.listen(4) == fm::OK, label + ": listen");
    std::uint16_t port = boundPort(srv);
    CHECK(port != 0, label + ": ephemeral port");
    CHECK(srv.isCloseOnExecEnabled(), label + ": listener CLOEXEC");

    NetSocket cli;
    IP::Type ct = clientType;
    CHECK(cli.open(NetSocket::TYPE_TCP, ct) == fm::OK, label + ": client open");
    CHECK(connectNonBlocking(cli, NetSocket::Address(target, port)), label + ": connect");
    cli.setTCPNoDelayEnabled(true);

    CHECK(srv.poll(NetSocket::POLL_TYPE_IN, 2000) == fm::OK, label + ": pending connection");
    NetSocket::Address peer;
    auto conn = srv.accept(peer);
    CHECK(conn && conn->isOpen(), label + ": accept");
    if (!conn) return;
    CHECK(peer.isInet() && peer.ip().isIPv4() == expectPeerV4 && peer.port() != 0,
          label + ": peer " + peer.ip().toString() + ":" + std::to_string(peer.port()));
    CHECK(conn->isCloseOnExecEnabled(), label + ": accepted CLOEXEC");
    CHECK(conn->getIPType() == st, label + ": accepted inherits ip type");

    CHECK(sendAll(cli, "hello server"), label + ": client send");
    CHECK(conn->poll(NetSocket::POLL_TYPE_IN, 2000) == fm::OK, label + ": readable");
    waitFor([&] { return conn->getAvailableBytes() >= 12; }, 1000);
    CHECK(conn->getAvailableBytes() == 12, label + ": available bytes " + std::to_string(conn->getAvailableBytes()));
    CHECK(recvSome(*conn) == "hello server", label + ": server recv");
    CHECK(sendAll(*conn, "hi client"), label + ": server send");
    CHECK(recvSome(cli) == "hi client", label + ": client recv");

    std::uint8_t buf[8];
    int n = -1;
    CHECK(conn->recv(buf, sizeof buf, n) == fm::ERR_BUSY, label + ": empty non-blocking recv -> ERR_BUSY");
    conn->close();
    CHECK(cli.poll(NetSocket::POLL_TYPE_IN, 2000) == fm::OK && cli.recv(buf, sizeof buf, n) == fm::OK && n == 0,
          label + ": peer close -> EOF (0 bytes)");
}

static volatile sig_atomic_t gAlarms = 0;
static void onAlarm(int) { gAlarms = gAlarms + 1; }

static void testTCP() {
    tcpRoundTrip(IP::TYPE_IPV4, IPAddress("127.0.0.1"), IP::TYPE_IPV4, IPAddress("127.0.0.1"), "tcp v4", true);
    if (gHaveV6) tcpRoundTrip(IP::TYPE_IPV6, IPAddress("::1"), IP::TYPE_IPV6, IPAddress("::1"), "tcp v6", false);
    else ++gSkipped;
    tcpRoundTrip(IP::TYPE_ANY, IPAddress("*"), IP::TYPE_IPV4, IPAddress("127.0.0.1"), "tcp dual-stack <- v4", true);
    if (gHaveV6) tcpRoundTrip(IP::TYPE_ANY, IPAddress("*"), IP::TYPE_ANY, IPAddress("::1"), "tcp dual-stack <- v6", false);
    else ++gSkipped;
    tcpRoundTrip(IP::TYPE_ANY, IPAddress("*"), IP::TYPE_ANY, IPAddress("127.0.0.1"), "tcp dual-stack <- dual v4", true);

    // Unconfigured / misuse
    NetSocket s;
    std::uint8_t b[4];
    int n = 0;
    CHECK(s.recv(b, 4, n) == fm::ERR_UNCONFIGURED && s.send(b, 4, n) == fm::ERR_UNCONFIGURED &&
              s.listen(1) == fm::ERR_UNCONFIGURED && s.poll(NetSocket::POLL_TYPE_IN, 0) == fm::ERR_UNCONFIGURED &&
              s.bind(NetSocket::Address(IPAddress("*"), 0)) == fm::ERR_UNCONFIGURED && s.getAvailableBytes() == -1,
          "closed socket -> ERR_UNCONFIGURED");
    IP::Type t = IP::TYPE_IPV4;
    CHECK(s.open(NetSocket::TYPE_TCP, t) == fm::OK && s.open(NetSocket::TYPE_TCP, t) == fm::ERR_ALREADY_IN_USE, "double open");
    CHECK(s.bind(NetSocket::Address(IPAddress("::1"), 0)) == fm::ERR_INVALID_PARAMETER, "v6 address on v4 socket");
    CHECK(s.isOpen(), "invalid parameter keeps the socket");
    CHECK(s.connectToHost(NetSocket::Address(IPAddress("*"), 1)) == fm::ERR_INVALID_PARAMETER, "connect to wildcard");
    CHECK(s.bind(NetSocket::Address(std::string("/tmp/x"))) == fm::ERR_INVALID_PARAMETER, "unix address on inet socket");
    NetSocket s2;
    CHECK(s2.open(NetSocket::Family::NONE, NetSocket::TYPE_TCP, t) == fm::ERR_INVALID_PARAMETER, "family NONE");
    s.close();
    CHECK(!s.isOpen(), "closed");

    // Port in use -> ERR_UNAVAILABLE and the socket is closed (Godot).
    {
        NetSocket a, c;
        IP::Type ta = IP::TYPE_IPV4, tc = IP::TYPE_IPV4;
        a.open(NetSocket::TYPE_TCP, ta);
        a.bind(NetSocket::Address(IPAddress("127.0.0.1"), 0));
        a.listen(1);
        c.open(NetSocket::TYPE_TCP, tc);
        CHECK(c.bind(NetSocket::Address(IPAddress("127.0.0.1"), boundPort(a))) == fm::ERR_UNAVAILABLE && !c.isOpen(),
              "bind to a used port -> ERR_UNAVAILABLE, closed");
    }
    // Connection refused -> FAILED, socket closed.
    {
        NetSocket tmp;
        IP::Type tt = IP::TYPE_IPV4;
        tmp.open(NetSocket::TYPE_TCP, tt);
        tmp.bind(NetSocket::Address(IPAddress("127.0.0.1"), 0));
        std::uint16_t deadPort = boundPort(tmp);
        tmp.close();
        NetSocket c;
        IP::Type tc = IP::TYPE_IPV4;
        c.open(NetSocket::TYPE_TCP, tc);
        c.setBlockingEnabled(false);
        fm::Error e = fm::ERR_BUSY;
        for (int i = 0; i < 100 && e == fm::ERR_BUSY; ++i) {
            e = c.connectToHost(NetSocket::Address(IPAddress("127.0.0.1"), deadPort));
            if (e == fm::ERR_BUSY) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(e == fm::FAILED && !c.isOpen(), "refused -> FAILED and closed");
    }
    // SIGPIPE: writing to a reset connection must fail, not kill the process.
    {
        struct sigaction old;
        struct sigaction dfl;
        std::memset(&dfl, 0, sizeof dfl);
        dfl.sa_handler = SIG_DFL;
        sigaction(SIGPIPE, &dfl, &old);  // default action would terminate us
        NetSocket srv, cli;
        IP::Type ts = IP::TYPE_IPV4, tc = IP::TYPE_IPV4;
        srv.open(NetSocket::TYPE_TCP, ts);
        srv.bind(NetSocket::Address(IPAddress("127.0.0.1"), 0));
        srv.listen(1);
        cli.open(NetSocket::TYPE_TCP, tc);
        connectNonBlocking(cli, NetSocket::Address(IPAddress("127.0.0.1"), boundPort(srv)));
        srv.poll(NetSocket::POLL_TYPE_IN, 2000);
        NetSocket::Address p;
        auto conn = srv.accept(p);
        conn->close();
        fm::Error e = fm::OK;
        std::string chunk(65536, 'x');
        for (int i = 0; i < 200 && e != fm::FAILED; ++i) {
            int sent = 0;
            e = cli.send(reinterpret_cast<const std::uint8_t*>(chunk.data()), static_cast<int>(chunk.size()), sent);
            if (e == fm::ERR_BUSY) cli.poll(NetSocket::POLL_TYPE_OUT, 10);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(e == fm::FAILED, "send after peer close -> FAILED (no SIGPIPE)");
        sigaction(SIGPIPE, &old, nullptr);
    }
    // EINTR: a signal without SA_RESTART must not turn poll/recv into FAILED.
    {
        struct sigaction sa;
        std::memset(&sa, 0, sizeof sa);
        sa.sa_handler = onAlarm;  // no SA_RESTART
        struct sigaction old;
        sigaction(SIGALRM, &sa, &old);
        NetSocket srv, cli;
        IP::Type ts = IP::TYPE_IPV4, tc = IP::TYPE_IPV4;
        srv.open(NetSocket::TYPE_TCP, ts);
        srv.bind(NetSocket::Address(IPAddress("127.0.0.1"), 0));
        srv.listen(1);
        cli.open(NetSocket::TYPE_TCP, tc);
        connectNonBlocking(cli, NetSocket::Address(IPAddress("127.0.0.1"), boundPort(srv)));
        srv.poll(NetSocket::POLL_TYPE_IN, 2000);
        NetSocket::Address p;
        auto conn = srv.accept(p);
        struct itimerval it;
        std::memset(&it, 0, sizeof it);
        it.it_interval.tv_usec = 20000;
        it.it_value.tv_usec = 20000;
        gAlarms = 0;
        setitimer(ITIMER_REAL, &it, nullptr);
        auto t0 = Clock::now();
        fm::Error pe = cli.poll(NetSocket::POLL_TYPE_IN, 250);
        long waited = msSince(t0);
        CHECK(pe == fm::ERR_BUSY && waited >= 240, "poll survives signals: " + std::to_string(pe) + " after " +
                                                        std::to_string(waited) + " ms, alarms " + std::to_string(gAlarms));
        CHECK(gAlarms >= 3, "signals were delivered during poll");
        cli.setBlockingEnabled(true);
        std::thread writer([&] { std::this_thread::sleep_for(std::chrono::milliseconds(150)); sendAll(*conn, "late"); });
        std::uint8_t buf[16];
        int n = 0;
        fm::Error re = cli.recv(buf, sizeof buf, n);
        writer.join();
        std::memset(&it, 0, sizeof it);
        setitimer(ITIMER_REAL, &it, nullptr);
        CHECK(re == fm::OK && n == 4 && std::memcmp(buf, "late", 4) == 0, "blocking recv retried across signals");
        sigaction(SIGALRM, &old, nullptr);
    }
}

static void testUDP() {
    for (IP::Type type : {IP::TYPE_IPV4, IP::TYPE_IPV6, IP::TYPE_ANY}) {
        const std::string label = type == IP::TYPE_IPV4 ? "udp v4" : type == IP::TYPE_IPV6 ? "udp v6" : "udp dual";
        if (type != IP::TYPE_IPV4 && !gHaveV6) { ++gSkipped; continue; }
        const IPAddress loop = type == IP::TYPE_IPV4 ? IPAddress("127.0.0.1") : IPAddress("::1");
        NetSocket a, b;
        IP::Type ta = type, tb = type;
        CHECK(a.open(NetSocket::TYPE_UDP, ta) == fm::OK && b.open(NetSocket::TYPE_UDP, tb) == fm::OK, label + ": open");
        CHECK(a.bind(NetSocket::Address(IPAddress("*"), 0)) == fm::OK && b.bind(NetSocket::Address(IPAddress("*"), 0)) == fm::OK,
              label + ": bind");
        a.setBlockingEnabled(false);
        b.setBlockingEnabled(false);
        std::uint8_t buf[64];
        int n = 0;
        IPAddress from;
        std::uint16_t fromPort = 0;
        CHECK(b.recvfrom(buf, sizeof buf, n, from, fromPort) == fm::ERR_BUSY, label + ": empty -> ERR_BUSY");
        const std::string msg = "datagram!";
        int sent = 0;
        CHECK(a.sendto(reinterpret_cast<const std::uint8_t*>(msg.data()), static_cast<int>(msg.size()), sent, loop,
                       boundPort(b)) == fm::OK && sent == static_cast<int>(msg.size()), label + ": sendto");
        CHECK(b.poll(NetSocket::POLL_TYPE_IN, 2000) == fm::OK, label + ": readable");
        CHECK(b.recvfrom(buf, sizeof buf, n, from, fromPort, true) == fm::OK && n == 9, label + ": peek");
        CHECK(b.recvfrom(buf, sizeof buf, n, from, fromPort) == fm::OK && n == 9 && std::string((char*)buf, 9) == msg,
              label + ": read after peek");
        CHECK(from == loop && fromPort == boundPort(a), label + ": source " + from.toString() + ":" + std::to_string(fromPort));
        CHECK(b.recv(buf, sizeof buf, n) == fm::ERR_BUSY, label + ": drained");
        fm::Error be = a.setBroadcastingEnabled(true);
        CHECK(type == IP::TYPE_IPV6 ? be == fm::ERR_UNAVAILABLE : be == fm::OK, label + ": broadcast option");
        if (type == IP::TYPE_IPV6) {
            CHECK(a.sendto(buf, 1, sent, IPAddress("127.0.0.1"), 9) == fm::ERR_INVALID_PARAMETER,
                  "udp v6-only: IPv4 target refused");
        }
        if (type == IP::TYPE_ANY) {
            // dual stack: an IPv4 peer talks to the IPv6 socket
            NetSocket v4;
            IP::Type t4 = IP::TYPE_IPV4;
            v4.open(NetSocket::TYPE_UDP, t4);
            v4.bind(NetSocket::Address(IPAddress("127.0.0.1"), 0));
            CHECK(v4.sendto(reinterpret_cast<const std::uint8_t*>("v4"), 2, sent, IPAddress("127.0.0.1"), boundPort(b)) == fm::OK,
                  "dual: v4 sendto");
            b.poll(NetSocket::POLL_TYPE_IN, 2000);
            CHECK(b.recvfrom(buf, sizeof buf, n, from, fromPort) == fm::OK && n == 2 && from.isIPv4() &&
                      from == IPAddress("127.0.0.1"), "dual: v4 source is mapped IPv4: " + from.toString());
        }
    }
    // Multicast options (kernel membership; no traffic needed).
    {
        NetSocket m;
        IP::Type t = IP::TYPE_IPV4;
        m.open(NetSocket::TYPE_UDP, t);
        m.bind(NetSocket::Address(IPAddress("*"), 0));
        CHECK(m.joinMulticastGroup(IPAddress("239.255.0.1"), "no-such-if0") == fm::ERR_INVALID_PARAMETER, "unknown interface");
        fm::Error j = m.joinMulticastGroup(IPAddress("239.255.0.1"), "lo");
        CHECK(j == fm::OK, "join 239.255.0.1 on lo: " + std::to_string(j));
        CHECK(m.leaveMulticastGroup(IPAddress("239.255.0.1"), "lo") == fm::OK, "leave on lo");
        CHECK(m.leaveMulticastGroup(IPAddress("239.255.0.1"), "lo") == fm::FAILED, "leave twice -> FAILED");
        NetSocket m6;
        IP::Type t6 = IP::TYPE_IPV6;
        m6.open(NetSocket::TYPE_UDP, t6);
        m6.bind(NetSocket::Address(IPAddress("*"), 0));
        CHECK(m6.joinMulticastGroup(IPAddress("239.255.0.1"), "lo") == fm::ERR_INVALID_PARAMETER, "v4 group on v6-only socket");
        NetSocket closed;
        CHECK(closed.joinMulticastGroup(IPAddress("239.255.0.1"), "") == fm::ERR_UNCONFIGURED, "multicast on closed socket");
    }
}

static std::string tmpDir() {
    char tmpl[] = "/tmp/fm_ns_XXXXXX";
    char* d = mkdtemp(tmpl);
    return d ? d : "/tmp";
}

static void testUnixSockets() {
    const std::string dir = tmpDir();
    const std::string path = dir + "/srv.sock";
    NetSocket srv;
    IP::Type ignored = IP::TYPE_NONE;
    CHECK(srv.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored) == fm::OK, "unix open");
    CHECK(srv.bind(NetSocket::Address(path)) == fm::OK && srv.listen(4) == fm::OK, "unix bind+listen");
    struct stat st;
    CHECK(::lstat(path.c_str(), &st) == 0 && S_ISSOCK(st.st_mode), "socket file created");
    NetSocket::Address self;
    CHECK(srv.getSocketAddress(&self) == fm::OK && self.isUnix() && self.getPath() == path, "unix socket address");

    // A second server must not steal a live socket (Godot unlinks it).
    {
        NetSocket thief;
        thief.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored);
        CHECK(thief.bind(NetSocket::Address(path)) == fm::ERR_ALREADY_IN_USE, "live socket -> ERR_ALREADY_IN_USE");
        CHECK(::lstat(path.c_str(), &st) == 0, "live socket file kept");
        srv.poll(NetSocket::POLL_TYPE_IN, 200);  // drain the probe connection
        NetSocket::Address pa;
        auto probe = srv.accept(pa);
        (void)probe;
    }

    NetSocket cli;
    cli.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored);
    CHECK(cli.connectToHost(NetSocket::Address(path)) == fm::OK, "unix connect");
    CHECK(srv.poll(NetSocket::POLL_TYPE_IN, 2000) == fm::OK, "unix pending");
    NetSocket::Address peer;
    auto conn = srv.accept(peer);
    CHECK(conn && conn->getFamily() == NetSocket::Family::UNIX, "unix accept");
    if (conn) {
        CHECK(conn->isCloseOnExecEnabled(), "accepted unix socket is CLOEXEC (Godot: never set)");
        CHECK(sendAll(cli, "ping"), "unix send");
        CHECK(recvSome(*conn) == "ping", "unix recv");
        IPAddress ip;
        std::uint16_t port;
        std::uint8_t b[4];
        int n;
        CHECK(conn->recvfrom(b, 4, n, ip, port) == fm::ERR_UNAVAILABLE, "recvfrom on unix -> ERR_UNAVAILABLE");
        conn->close();
        CHECK(::lstat(path.c_str(), &st) == 0, "closing an accepted end keeps the file");
    }
    cli.close();
    srv.close();
    CHECK(::lstat(path.c_str(), &st) != 0, "server close unlinks its socket file");

    // Stale socket file (no listener) is replaced.
    {
        int raw = ::socket(AF_UNIX, SOCK_STREAM, 0);
        struct sockaddr_un a;
        std::memset(&a, 0, sizeof a);
        a.sun_family = AF_UNIX;
        std::strcpy(a.sun_path, path.c_str());
        ::bind(raw, reinterpret_cast<struct sockaddr*>(&a), sizeof a);
        ::close(raw);
        NetSocket s;
        s.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored);
        CHECK(s.bind(NetSocket::Address(path)) == fm::OK, "stale socket file replaced");
    }
    // A regular file is never removed.
    {
        const std::string file = dir + "/regular";
        FILE* f = std::fopen(file.c_str(), "w");
        std::fputs("keep", f);
        std::fclose(f);
        NetSocket s;
        s.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored);
        CHECK(s.bind(NetSocket::Address(file)) == fm::ERR_ALREADY_EXISTS && ::lstat(file.c_str(), &st) == 0, "regular file kept");
        // A symlink to a stale socket is not followed or removed.
        const std::string stale = dir + "/stale.sock", link = dir + "/link.sock";
        int raw = ::socket(AF_UNIX, SOCK_STREAM, 0);
        struct sockaddr_un a;
        std::memset(&a, 0, sizeof a);
        a.sun_family = AF_UNIX;
        std::strcpy(a.sun_path, stale.c_str());
        ::bind(raw, reinterpret_cast<struct sockaddr*>(&a), sizeof a);
        ::close(raw);
        CHECK(::symlink(stale.c_str(), link.c_str()) == 0, "make symlink");
        NetSocket s2;
        s2.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored);
        CHECK(s2.bind(NetSocket::Address(link)) == fm::ERR_ALREADY_EXISTS && ::lstat(link.c_str(), &st) == 0 &&
                  ::lstat(stale.c_str(), &st) == 0, "symlink not removed");
        ::unlink(link.c_str());
        ::unlink(stale.c_str());
        ::unlink(file.c_str());
    }
    // A failed bind deletes nothing (Godot marks unlink before bind).
    {
        NetSocket s;
        s.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored);
        CHECK(s.bind(NetSocket::Address(dir + "/missing-dir/x.sock")) == fm::ERR_UNAVAILABLE && !s.isOpen(),
              "bind into a missing directory -> ERR_UNAVAILABLE");
    }
    // sun_path limit: 107 bytes fit, 108 do not.
    {
        struct sockaddr_un probe;
        const std::size_t cap = sizeof(probe.sun_path);
        std::string p107 = "/tmp/" + std::string(cap - 1 - 5, 'q');
        std::string p108 = p107 + "q";
        NetSocket s, s2, s3;
        s.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored);
        CHECK(s.connectToHost(NetSocket::Address(p107)) == fm::FAILED, "107-byte path is tried (ENOENT -> FAILED)");
        s2.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored);
        CHECK(s2.connectToHost(NetSocket::Address(p108)) == fm::ERR_INVALID_PARAMETER, "108-byte path refused");
        s3.open(NetSocket::Family::UNIX, NetSocket::TYPE_TCP, ignored);
        CHECK(s3.connectToHost(NetSocket::Address(std::string("/tmp/a\0b", 8))) == fm::ERR_INVALID_PARAMETER,
              "embedded NUL in path refused");
    }
    // close-on-exec can be switched off and on.
    {
        NetSocket s;
        IP::Type t = IP::TYPE_IPV4;
        s.open(NetSocket::TYPE_UDP, t);
        CHECK(s.isCloseOnExecEnabled(), "CLOEXEC by default");
        s.setCloseOnExecEnabled(false);
        CHECK(!s.isCloseOnExecEnabled(), "CLOEXEC cleared (Godot ignores the argument)");
        s.setCloseOnExecEnabled(true);
        CHECK(s.isCloseOnExecEnabled(), "CLOEXEC set again");
    }
    ::rmdir(dir.c_str());
}

static void testErrorMapping() {
    CHECK(NetSocket::classifyError(EAGAIN) == NetSocket::ERR_NET_WOULD_BLOCK, "EAGAIN");
    CHECK(NetSocket::classifyError(EISCONN) == NetSocket::ERR_NET_IS_CONNECTED, "EISCONN");
    CHECK(NetSocket::classifyError(EINPROGRESS) == NetSocket::ERR_NET_IN_PROGRESS &&
              NetSocket::classifyError(EALREADY) == NetSocket::ERR_NET_IN_PROGRESS, "EINPROGRESS/EALREADY");
    CHECK(NetSocket::classifyError(EINTR) == NetSocket::ERR_NET_IN_PROGRESS, "EINTR -> in progress (FM)");
    CHECK(NetSocket::classifyError(EADDRINUSE) == NetSocket::ERR_NET_ADDRESS_INVALID_OR_UNAVAILABLE &&
              NetSocket::classifyError(EINVAL) == NetSocket::ERR_NET_ADDRESS_INVALID_OR_UNAVAILABLE &&
              NetSocket::classifyError(EADDRNOTAVAIL) == NetSocket::ERR_NET_ADDRESS_INVALID_OR_UNAVAILABLE, "address errors");
    CHECK(NetSocket::classifyError(EACCES) == NetSocket::ERR_NET_UNAUTHORIZED, "EACCES");
    CHECK(NetSocket::classifyError(ENOBUFS) == NetSocket::ERR_NET_BUFFER_TOO_SMALL, "ENOBUFS");
    CHECK(NetSocket::classifyError(ECONNRESET) == NetSocket::ERR_NET_OTHER, "ECONNRESET -> other");

    NetSocket::Address none;
    CHECK(!none.isValid() && none.getFamily() == NetSocket::Family::NONE, "empty Address");
    NetSocket::Address in(IPAddress("10.0.0.1"), 80);
    CHECK(in.isInet() && in.isValid() && in.port() == 80 && in.ip() == IPAddress("10.0.0.1"), "inet Address");
    sockaddr_storage ss;
    CHECK(NetSocket::setAddrStorage(&ss, IPAddress("10.0.0.1"), 80, IP::TYPE_IPV6) == 0, "v4 into v6-only storage refused");
    CHECK(NetSocket::setAddrStorage(&ss, IPAddress("::1"), 80, IP::TYPE_IPV4) == 0, "v6 into v4 storage refused");
    CHECK(NetSocket::setAddrStorage(&ss, IPAddress("10.0.0.1"), 80, IP::TYPE_ANY) == sizeof(sockaddr_in6), "v4 mapped into dual");
    IPAddress back;
    std::uint16_t port = 0;
    NetSocket::setIPPort(&ss, &back, &port);
    CHECK(back == IPAddress("10.0.0.1") && port == 80, "setIPPort round trip");
    CHECK(NetSocket::setAddrStorage(&ss, IPAddress("*"), 81, IP::TYPE_IPV4) == sizeof(sockaddr_in) &&
              reinterpret_cast<sockaddr_in*>(&ss)->sin_addr.s_addr == htonl(INADDR_ANY), "wildcard -> INADDR_ANY");
}

static void testSyslog() {
    std::vector<std::pair<int, std::string>> got;
    fm::SyslogLogger log("", false, [&](int p, const std::string& m) { got.emplace_back(p, m); });
    log.logf("value %d %s", 42, "ok");
    log.logfError("bad %s", "thing");
    log.logError("func", "file.cpp", 12, "x != y", "explained", false, fm::LogSink::ERR_WARNING);
    log.logError(nullptr, nullptr, 3, nullptr, nullptr);
    log.logf("%s", std::string(2000, 'z').c_str());
    log.logf("100%% %s", "%n%n%s");  // a message is never re-used as a format
    CHECK(got.size() == 6, "syslog writes: " + std::to_string(got.size()));
    if (got.size() == 6) {
        CHECK(got[0].first == fm::SyslogLogger::PRIORITY_INFO && got[0].second == "value 42 ok", "info line");
        CHECK(got[1].first == fm::SyslogLogger::PRIORITY_ERR && got[1].second == "bad thing", "error line");
        CHECK(got[2].first == fm::SyslogLogger::PRIORITY_WARNING &&
                  got[2].second == "**WARNING**: explained\n   At: file.cpp:12:func() - x != y", "Godot print_error format: " + got[2].second);
        CHECK(got[3].first == fm::SyslogLogger::PRIORITY_ERR && got[3].second == "**ERROR**: \n   At: :3:() - ", "null pointers safe");
        CHECK(got[4].second.size() == 2000, "long message not truncated");
        CHECK(got[5].second == "100% %n%n%s", "format text passed through literally");
    }
    log.setPrintLineEnabled(false);
    log.logf("hidden");
    log.setPrintErrorEnabled(false);
    log.logfError("hidden");
    log.logError("f", "f", 1, "c", "r");
    CHECK(got.size() == 6, "should_log switches");
    // Real syslog: must simply not crash (ident owned by the logger).
    {
        fm::SyslogLogger real("fm-engine-test", true);
        real.logf("FM Engine net_socket_test syslog line");
    }
    CHECK(true, "real syslog call");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testIPAddress();
    testIPAddressVsInetPton();
    testResolver();
    testTCP();
    testUDP();
    testUnixSockets();
    testErrorMapping();
    testSyslog();
    if (gSkipped) std::printf("skipped %d IPv6 loopback case(s): no ::1 on this host\n", gSkipped);
    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail ? 1 : 0;
}
