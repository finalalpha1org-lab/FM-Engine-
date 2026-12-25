// ============================================================================
// FM Engine — Core: IPAddress (ported from Godot core/io/ip_address.h, MIT)
// ----------------------------------------------------------------------------
// An IPv4/IPv6 address representation, ported from Godot's IPAddress,
// adapted to FM Engine.
//
//   IPAddress — represents an IPv4 or IPv6 address with:
//               - parse from string ("192.168.1.1" or "::1")
//               - serialize to string
//               - compare equality
//               - IPv4/IPv6 access
//               - wildcard (0.0.0.0 / ::) detection
//
// Design notes (from Godot):
//   - Uses a union of field8[16], field16[8], field32[4] for compact
//     storage of both IPv4 (4 bytes) and IPv6 (16 bytes).
//   - valid + wildcard flags track state.
//
// FM Engine adaptation:
//   - Uses std::string instead of Godot's String.
//   - Same union layout for memory efficiency.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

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

public:
    IPAddress() { clear(); }

    IPAddress(const std::string& pString) {
        clear();
        if (pString.empty()) return;
        // Try IPv4 first (simpler), then IPv6.
        if (parseIPv4(pString, 0, field8)) {
            valid = true;
            bool allZero = true;
            for (int i = 0; i < 16; ++i) {
                if (field8[i] != 0) { allZero = false; break; }
            }
            wildcard = allZero;
            return;
        }
        if (parseIPv6(pString, *this)) {
            valid = true;
            bool allZero = true;
            for (int i = 0; i < 16; ++i) {
                if (field8[i] != 0) { allZero = false; break; }
            }
            wildcard = allZero;
        }
    }

    IPAddress(std::uint32_t pA, std::uint32_t pB, std::uint32_t pC,
              std::uint32_t pD, bool pIsV6 = false) {
        clear();
        field8[0] = static_cast<std::uint8_t>(pA & 0xFF);
        field8[1] = static_cast<std::uint8_t>((pA >> 8) & 0xFF);
        field8[2] = static_cast<std::uint8_t>((pA >> 16) & 0xFF);
        field8[3] = static_cast<std::uint8_t>((pA >> 24) & 0xFF);
        field8[4] = static_cast<std::uint8_t>(pB & 0xFF);
        field8[5] = static_cast<std::uint8_t>((pB >> 8) & 0xFF);
        field8[6] = static_cast<std::uint8_t>((pB >> 16) & 0xFF);
        field8[7] = static_cast<std::uint8_t>((pB >> 24) & 0xFF);
        field8[8] = static_cast<std::uint8_t>(pC & 0xFF);
        field8[9] = static_cast<std::uint8_t>((pC >> 8) & 0xFF);
        field8[10] = static_cast<std::uint8_t>((pC >> 16) & 0xFF);
        field8[11] = static_cast<std::uint8_t>((pC >> 24) & 0xFF);
        field8[12] = static_cast<std::uint8_t>(pD & 0xFF);
        field8[13] = static_cast<std::uint8_t>((pD >> 8) & 0xFF);
        field8[14] = static_cast<std::uint8_t>((pD >> 16) & 0xFF);
        field8[15] = static_cast<std::uint8_t>((pD >> 24) & 0xFF);
        valid = true;
        if (pIsV6) {
            // Mark as IPv6 by checking if it's not a valid IPv4.
        }
        // Check wildcard.
        bool allZero = true;
        for (int i = 0; i < 16; ++i) {
            if (field8[i] != 0) { allZero = false; break; }
        }
        wildcard = allZero;
    }

    void clear() {
        for (int i = 0; i < 16; ++i) field8[i] = 0;
        valid = false;
        wildcard = false;
    }

    bool isWildcard() const { return wildcard; }
    bool isValid() const { return valid; }

    bool isIPv4() const {
        return valid && field8[0] <= 255 && field8[1] <= 255 &&
               field8[2] <= 255 && field8[3] <= 255 &&
               field8[4] == 0 && field8[5] == 0 && field8[6] == 0 &&
               field8[7] == 0 && field8[8] == 0 && field8[9] == 0 &&
               field8[10] == 0 && field8[11] == 0 && field8[12] == 0 &&
               field8[13] == 0 && field8[14] == 0 && field8[15] == 0;
    }

    const std::uint8_t* getIPv4() const { return field8; }
    void setIPv4(const std::uint8_t* pIp) {
        for (int i = 0; i < 4; ++i) field8[i] = pIp[i];
        for (int i = 4; i < 16; ++i) field8[i] = 0;
        valid = true;
        bool allZero = true;
        for (int i = 0; i < 16; ++i) {
            if (field8[i] != 0) { allZero = false; break; }
        }
        wildcard = allZero;
    }

    const std::uint8_t* getIPv6() const { return field8; }
    void setIPv6(const std::uint8_t* pBuf) {
        for (int i = 0; i < 16; ++i) field8[i] = pBuf[i];
        valid = true;
        bool allZero = true;
        for (int i = 0; i < 16; ++i) {
            if (field8[i] != 0) { allZero = false; break; }
        }
        wildcard = allZero;
    }

    std::string toString() const {
        if (!valid) return "";
        if (isIPv4()) {
            char buf[IPV4_MAX_STRING_LENGTH];
            std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
                          field8[0], field8[1], field8[2], field8[3]);
            return buf;
        } else {
            char buf[IPV6_MAX_STRING_LENGTH];
            std::snprintf(buf, sizeof(buf),
                          "%x:%x:%x:%x:%x:%x:%x:%x",
                          field16[0], field16[1], field16[2], field16[3],
                          field16[4], field16[5], field16[6], field16[7]);
            return buf;
        }
    }

    explicit operator std::string() const { return toString(); }

    bool operator==(const IPAddress& pIp) const {
        if (pIp.valid != valid) return false;
        if (!valid) return false;
        for (int i = 0; i < 4; i++) {
            if (field32[i] != pIp.field32[i]) return false;
        }
        return true;
    }

    bool operator!=(const IPAddress& pIp) const {
        if (pIp.valid != valid) return true;
        if (!valid) return true;
        for (int i = 0; i < 4; i++) {
            if (field32[i] != pIp.field32[i]) return true;
        }
        return false;
    }

    static bool isValidIPAddress(const std::string& pString) {
        IPAddress ip(pString);
        return ip.isValid();
    }

private:
    static bool parseIPv4(const std::string& pString, int pStart,
                          std::uint8_t* rDest) {
        int len = static_cast<int>(pString.size());
        int numDots = 0;
        for (int i = pStart; i < len; ++i) {
            if (pString[i] == '.') numDots++;
        }
        if (numDots != 3) return false;

        int curVal = 0;
        int curCount = 0;
        int idx = 0;
        for (int i = pStart; i <= len; ++i) {
            char c = (i < len) ? pString[i] : '.';
            if (c == '.' || c == '\0') {
                if (curCount == 0) return false;
                if (curVal > 255) return false;
                rDest[idx++] = static_cast<std::uint8_t>(curVal);
                curVal = 0;
                curCount = 0;
                if (c == '\0') break;
            } else if (c >= '0' && c <= '9') {
                curVal = curVal * 10 + (c - '0');
                curCount++;
                if (curCount > 3) return false;
            } else {
                return false;
            }
        }
        return idx == 4;
    }

    static bool parseIPv6(const std::string& pString, IPAddress& rIp) {
        // Simple IPv6 parser: handles :: compression.
        // For the port, we'll handle the common case of full or
        // partially compressed IPv6 addresses.
        // Split by "::"
        auto dblColon = pString.find("::");
        std::vector<std::string> left, right;
        if (dblColon != std::string::npos) {
            std::string before = pString.substr(0, dblColon);
            std::string after = pString.substr(dblColon + 2);
            if (!before.empty()) {
                auto comma = before.find(',');
                // Simple split by ':'
                std::string part;
                for (char c : before) {
                    if (c == ':') {
                        if (!part.empty()) left.push_back(part);
                        part.clear();
                    } else {
                        part += c;
                    }
                }
                if (!part.empty()) left.push_back(part);
            }
            if (!after.empty()) {
                std::string part;
                for (char c : after) {
                    if (c == ':') {
                        if (!part.empty()) right.push_back(part);
                        part.clear();
                    } else {
                        part += c;
                    }
                }
                if (!part.empty()) right.push_back(part);
            }
        } else {
            std::string part;
            for (char c : pString) {
                if (c == ':') {
                    if (!part.empty()) left.push_back(part);
                    part.clear();
                } else {
                    part += c;
                }
            }
            if (!part.empty()) left.push_back(part);
        }

        // Parse hex groups into 16-bit values.
        std::vector<std::uint16_t> groups;
        for (const auto& g : left) {
            try { groups.push_back(
                static_cast<std::uint16_t>(std::stoul(g, nullptr, 16))); }
            catch (...) { return false; }
        }
        for (const auto& g : right) {
            try { groups.push_back(
                static_cast<std::uint16_t>(std::stoul(g, nullptr, 16))); }
            catch (...) { return false; }
        }

        if (groups.size() > 8) return false;

        // Fill in the zero groups for ::
        if (dblColon != std::string::npos) {
            int zeroCount = 8 - static_cast<int>(groups.size());
            if (zeroCount < 1) return false;
            std::vector<std::uint16_t> full;
            for (auto g : groups) {
                if (full.size() == static_cast<std::size_t>(left.size())) {
                    for (int z = 0; z < zeroCount; ++z) full.push_back(0);
                }
                full.push_back(g);
            }
            groups = full;
        }

        if (static_cast<int>(groups.size()) != 8) return false;

        for (int i = 0; i < 8; ++i) rIp.field16[i] = groups[i];
        return true;
    }
};

}  // namespace fm
