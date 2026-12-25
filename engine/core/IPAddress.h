// ============================================================================
// FM Engine — Core: IPAddress (ported from Godot core/io/ip_address.{h,cpp},
// commit 1d0a6fe, MIT)
// ----------------------------------------------------------------------------
// One 16-byte IPv6 address; IPv4 addresses are stored IPv4-mapped
// (::ffff:a.b.c.d) exactly like Godot, so a dual-stack socket can use any
// address directly and NetSocket can memcpy it into sockaddr_in6.
//
// Kept 1:1 from Godot:
//   * "*" is the wildcard (bind to any address); it is *not* a valid address.
//   * Strings containing ':' and shorter than 40 chars are parsed as IPv6
//     (one "::" shortening, 1-4 hex digits per group, "::ffff:1.2.3.4"
//     mapped form); strings shorter than 16 chars as IPv4.
//   * toString(): dotted quad for IPv4, otherwise 8 lower-case hex groups
//     without shortening ("0:0:0:0:0:0:0:1"), "*" for the wildcard.
//   * operator== is false when either side is invalid (Godot semantics).
//   * IPAddress(a,b,c,d) builds a mapped IPv4; with is_v6 each argument is
//     a big-endian 32-bit word.
//
// Fixed / added over Godot (and over FM's previous port, which stored IPv4
// in bytes 0..3, printed IPv6 groups in host byte order and accepted
// "0x10::", " 1::" and groups > 0xffff through std::stoul):
//   * IPv4 octets with leading zeros ("010.1.1.1") are rejected. Many
//     resolvers read them as octal, so accepting them lets an address
//     filter be bypassed (CVE-2021-29921 class); inet_pton rejects them too.
//   * toRFC5952String(): canonical IPv6 text ("::1", "2001:db8::1",
//     "::ffff:1.2.3.4") for logs and URLs.
//   * "::" standing for zero groups ("1:2:3:4:5:6:7::8") is rejected
//     (RFC 4291 §2.2), and so is "0:0:0:0:0:ffff::1.2.3.4"; Godot also
//     turned "0:0:0:0:ffff::1.2.3.4" (FFFF not next to the IPv4 part) into
//     ::ffff:1.2.3.4. Both found by fuzzing against glibc inet_pton.
//   * Hash functor for unordered containers.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace fm {

struct IPAddress {
private:
    union {
        std::uint8_t field8[16];
        std::uint16_t field16[8];
        std::uint32_t field32[4];
    };

    enum {
        IPV4_MAX_STRING_LENGTH = 16,
        IPV6_MAX_STRING_LENGTH = 40,
    };

    bool valid = false;
    bool wildcard = false;

    static std::uint16_t bswap16(std::uint16_t v) { return static_cast<std::uint16_t>((v << 8) | (v >> 8)); }

    // Godot _parse_ipv6, line by line. Groups are accumulated in host order
    // and byte-swapped to network order when complete.
    static bool parseIPv6(const std::string& s, IPAddress& r) {
        const int len = static_cast<int>(s.size());
        int cur = 0;
        int shift = -1;
        for (int i = 0; i < len; i++) {
            for (int j = i; j < len; j++) {
                const char c = s[j];
                if (c == ':') {
                    if (j + 1 == len) return false;  // Can't end with a colon (unless part of "::").
                    if (s[j + 1] == ':') {
                        if (shift > -1) return false;  // Only one shortening allowed.
                        shift = (j == 0) ? cur : cur + 1;
                        j++;
                    } else if (i == j) {
                        return false;  // Stray colon.
                    }
                    i = j;
                    break;
                }
                if (j - i > 3) return false;  // More than 4 hex digits.
                if (c >= '0' && c <= '9') {
                    r.field16[cur] = static_cast<std::uint16_t>((r.field16[cur] << 4) | (c - '0'));
                } else if (c >= 'a' && c <= 'f') {
                    r.field16[cur] = static_cast<std::uint16_t>((r.field16[cur] << 4) | (10 + (c - 'a')));
                } else if (c >= 'A' && c <= 'F') {
                    r.field16[cur] = static_cast<std::uint16_t>((r.field16[cur] << 4) | (10 + (c - 'A')));
                } else if (c == '.') {
                    // IPv4-mapped IPv6 ("::FFFF:127.0.0.1").
                    if (cur < 1 || r.field16[cur - 1] != 0xFFFF) return false;  // Must follow FFFF.
                    if (shift < 0 && cur != 6) return false;  // "0:0:0:0:0:FFFF:127.0.0.1".
                    // FM: "::" right before the IPv4 part means FFFF is not
                    // adjacent to it ("0:0:0:0:ffff::1.2.3.4" is not a mapped
                    // address; Godot rewrote it to ::ffff:1.2.3.4), and "::"
                    // must still stand for at least one group (6 groups +
                    // "::" + IPv4 is too long; a leading "::" counted its own).
                    if (shift >= 0 && shift == cur) return false;
                    if ((shift > 0 && cur > 5) || (shift == 0 && cur > 6)) return false;
                    r.field16[cur] = 0;
                    r.field16[cur - 1] = 0;
                    while (cur > 0) {  // Only zero groups allowed before FFFF.
                        cur--;
                        if (r.field16[cur] != 0) return false;
                    }
                    r.field16[5] = 0xFFFF;
                    return parseIPv4(s, i, &r.field8[12]);
                } else {
                    return false;
                }
                if (j + 1 == len) i = j;
            }
            r.field16[cur] = bswap16(r.field16[cur]);
            cur += 1;
            if (cur > 8 || (cur == 8 && i + 1 != len)) return false;
        }
        if (shift < 0) return cur == 8;           // Needs 8 groups.
        if (shift > 7) return false;               // Can't shorten more than this.
        // FM: "::" must stand for at least one group. Godot accepts
        // "1:2:3:4:5:6:7::8" (8 explicit groups + "::"). A leading "::"
        // (shift 0) already counted its zero group, so 8 is fine there.
        if (cur == 8 && shift > 0) return false;
        if (shift == cur || cur == 8) return true; // Nothing to move (fields are zeroed).
        const int pad = 8 - cur;
        const int blankEnd = shift + pad;
        for (int i = 7; i > shift; i--) {
            if (i < blankEnd) {
                r.field16[i] = 0;
            } else {
                r.field16[i] = r.field16[i - pad];
                r.field16[i - pad] = 0;
            }
        }
        return true;
    }

    // Godot _parse_ipv4 plus the leading-zero rule.
    static bool parseIPv4(const std::string& s, int start, std::uint8_t* dest) {
        const int len = static_cast<int>(s.size());
        int cur = 0;
        unsigned next = 0;
        int digits = 0;
        bool leadingZero = false;
        for (int i = start; i < len; i++) {
            const char c = s[i];
            if (c == '.') {
                if (digits == 0) return false;
                dest[cur] = static_cast<std::uint8_t>(next);
                next = 0;
                digits = 0;
                leadingZero = false;
                cur++;
                if (cur > 3) return false;
            } else if (c >= '0' && c <= '9') {
                if (leadingZero) return false;  // "01", "00": ambiguous (octal) — rejected.
                if (digits == 0 && c == '0') leadingZero = true;
                digits++;
                next = next * 10 + static_cast<unsigned>(c - '0');
                if (next > 255) return false;
            } else {
                return false;  // Invalid character.
            }
        }
        if (digits == 0) return false;
        dest[cur] = static_cast<std::uint8_t>(next);
        return cur == 3;
    }

public:
    IPAddress() { clear(); }

    IPAddress(const std::string& s) {  // NOLINT: implicit like Godot's String ctor.
        clear();
        if (s == "*") {
            wildcard = true;  // Not a valid address.
        } else if (s.size() < IPV6_MAX_STRING_LENGTH && s.find(':') != std::string::npos) {
            valid = parseIPv6(s, *this);
            if (!valid) std::memset(field8, 0, sizeof(field8));
        } else if (s.size() < IPV4_MAX_STRING_LENGTH) {
            field16[5] = 0xFFFF;
            valid = parseIPv4(s, 0, &field8[12]);
            if (!valid) std::memset(field8, 0, sizeof(field8));
        }
    }
    IPAddress(const char* s) : IPAddress(std::string(s ? s : "")) {}  // NOLINT

    IPAddress(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d, bool isV6 = false) {
        clear();
        valid = true;
        if (!isV6) {
            field16[5] = 0xFFFF;
            field8[12] = static_cast<std::uint8_t>(a);
            field8[13] = static_cast<std::uint8_t>(b);
            field8[14] = static_cast<std::uint8_t>(c);
            field8[15] = static_cast<std::uint8_t>(d);
        } else {
            const std::uint32_t w[4] = {a, b, c, d};
            for (int k = 0; k < 4; ++k) {
                field8[k * 4 + 0] = static_cast<std::uint8_t>(w[k] >> 24);
                field8[k * 4 + 1] = static_cast<std::uint8_t>(w[k] >> 16);
                field8[k * 4 + 2] = static_cast<std::uint8_t>(w[k] >> 8);
                field8[k * 4 + 3] = static_cast<std::uint8_t>(w[k]);
            }
        }
    }

    void clear() {
        std::memset(field8, 0, sizeof(field8));
        valid = false;
        wildcard = false;
    }

    bool isWildcard() const { return wildcard; }
    bool isValid() const { return valid; }
    bool isIPv4() const { return field32[0] == 0 && field32[1] == 0 && field16[4] == 0 && field16[5] == 0xFFFF; }

    // Godot returns the mapped tail even for IPv6 (never null).
    const std::uint8_t* getIPv4() const { return &field8[12]; }
    void setIPv4(const std::uint8_t* ip) {
        clear();
        valid = true;
        field16[5] = 0xFFFF;
        std::memcpy(&field8[12], ip, 4);
    }
    const std::uint8_t* getIPv6() const { return field8; }
    void setIPv6(const std::uint8_t* buf) {
        clear();
        valid = true;
        std::memcpy(field8, buf, 16);
    }

    std::string toString() const {
        if (wildcard) return "*";
        if (!valid) return "";
        char buf[48];
        if (isIPv4()) {
            std::snprintf(buf, sizeof buf, "%u.%u.%u.%u", field8[12], field8[13], field8[14], field8[15]);
            return buf;
        }
        std::string out;
        for (int i = 0; i < 8; i++) {
            if (i > 0) out += ':';
            std::snprintf(buf, sizeof buf, "%x", static_cast<unsigned>((field8[i * 2] << 8) | field8[i * 2 + 1]));
            out += buf;
        }
        return out;
    }
    explicit operator std::string() const { return toString(); }

    // RFC 5952 §4: lower case, no leading zeros, the longest run (>= 2) of
    // zero groups shortened to "::" (first one on ties), mapped IPv4 as
    // "::ffff:a.b.c.d".
    std::string toRFC5952String() const {
        if (wildcard) return "*";
        if (!valid) return "";
        char buf[48];
        if (isIPv4()) {
            std::snprintf(buf, sizeof buf, "::ffff:%u.%u.%u.%u", field8[12], field8[13], field8[14], field8[15]);
            return buf;
        }
        unsigned g[8];
        for (int i = 0; i < 8; i++) g[i] = static_cast<unsigned>((field8[i * 2] << 8) | field8[i * 2 + 1]);
        int bestStart = -1, bestLen = 0;
        for (int i = 0; i < 8;) {
            if (g[i] != 0) { ++i; continue; }
            int j = i;
            while (j < 8 && g[j] == 0) ++j;
            if (j - i > bestLen) { bestStart = i; bestLen = j - i; }
            i = j;
        }
        if (bestLen < 2) bestStart = -1;
        std::string out;
        for (int i = 0; i < 8; i++) {
            if (i == bestStart) {
                out += "::";
                i += bestLen - 1;
                continue;
            }
            if (!out.empty() && out.back() != ':') out += ':';
            std::snprintf(buf, sizeof buf, "%x", g[i]);
            out += buf;
        }
        return out;
    }

    bool operator==(const IPAddress& o) const {
        if (o.valid != valid || !valid) return false;
        return std::memcmp(field8, o.field8, 16) == 0;
    }
    bool operator!=(const IPAddress& o) const { return !(*this == o); }

    static bool isValidIPAddress(const std::string& s) {
        IPAddress a;
        if (s.size() < IPV6_MAX_STRING_LENGTH && s.find(':') != std::string::npos) return parseIPv6(s, a);
        if (s.size() < IPV4_MAX_STRING_LENGTH) return parseIPv4(s, 0, &a.field8[12]);
        return false;
    }

    struct Hash {
        std::size_t operator()(const IPAddress& a) const {
            std::uint64_t h = 1469598103934665603ull;  // FNV-1a
            for (int i = 0; i < 16; ++i) { h ^= a.field8[i]; h *= 1099511628211ull; }
            h ^= static_cast<std::uint64_t>(a.valid) | (static_cast<std::uint64_t>(a.wildcard) << 1);
            return static_cast<std::size_t>(h * 1099511628211ull);
        }
    };
};

}  // namespace fm
