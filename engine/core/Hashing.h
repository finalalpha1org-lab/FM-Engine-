// ============================================================================
// FM Engine — Core: Hashing (MD5 / SHA-1 / SHA-256 + HashingContext)
// ----------------------------------------------------------------------------
// Godot reference: core/crypto/hashing_context.{h,cpp}, core/math/crypto_core
// (CryptoCore::MD5Context / SHA1Context / SHA256Context — backed by mbedTLS),
// and FileAccess::get_md5 / get_sha256 / get_multiple_md5.
//
// FM Engine has no mbedTLS dependency in core, so the three digests are
// implemented here directly from their specifications (RFC 1321, FIPS 180-4).
// They are streaming (update() may be called any number of times with any
// chunk sizes) and allocation-free.
//
// Improvements over the Godot API surface:
//   - Header-only, no third-party crypto library required for file hashing.
//   - HashingContext::start() can be called again to reuse the object
//     (Godot errors with ERR_ALREADY_IN_USE until finish()).
//   - toHex() helper produces the exact lowercase hex strings Godot returns
//     from String::md5_text() / sha256_text().
//
// NOTE: MD5 and SHA-1 are provided for content fingerprinting / cache keys /
// Godot compatibility only — never use them for security.
//
// License: MIT (FM Engine). Algorithms are public specifications.
// ============================================================================
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fm {
namespace hashing {

inline std::string toHex(const std::uint8_t* pData, std::size_t pLen) {
    static const char* kHex = "0123456789abcdef";
    std::string out;
    out.resize(pLen * 2);
    for (std::size_t i = 0; i < pLen; ++i) {
        out[i * 2] = kHex[pData[i] >> 4];
        out[i * 2 + 1] = kHex[pData[i] & 0x0F];
    }
    return out;
}

template <std::size_t N>
inline std::string toHex(const std::array<std::uint8_t, N>& pDigest) {
    return toHex(pDigest.data(), N);
}

inline std::uint32_t rotl32(std::uint32_t pX, int pN) {
    return (pX << pN) | (pX >> (32 - pN));
}
inline std::uint32_t rotr32(std::uint32_t pX, int pN) {
    return (pX >> pN) | (pX << (32 - pN));
}

// ----------------------------------------------------------------------------
// Shared 64-byte block buffering for the Merkle–Damgård family.
// ----------------------------------------------------------------------------
template <class Derived>
class BlockHash64 {
public:
    void update(const void* pData, std::size_t pLen) {
        const auto* p = static_cast<const std::uint8_t*>(pData);
        totalLen_ += pLen;
        if (bufLen_ > 0) {
            std::size_t take = 64 - bufLen_;
            if (take > pLen) take = pLen;
            std::memcpy(buf_ + bufLen_, p, take);
            bufLen_ += take;
            p += take;
            pLen -= take;
            if (bufLen_ == 64) {
                static_cast<Derived*>(this)->block(buf_);
                bufLen_ = 0;
            }
        }
        while (pLen >= 64) {
            static_cast<Derived*>(this)->block(p);
            p += 64;
            pLen -= 64;
        }
        if (pLen > 0) {
            std::memcpy(buf_, p, pLen);
            bufLen_ = pLen;
        }
    }
    void update(const std::string& pStr) { update(pStr.data(), pStr.size()); }

protected:
    // Appends the 0x80 terminator, zero padding and the 64-bit bit length
    // (little- or big-endian depending on the algorithm).
    void pad(bool pBigEndianLength) {
        const std::uint64_t bits = totalLen_ * 8u;
        std::uint8_t one = 0x80;
        std::uint8_t zero = 0x00;
        // update() would also bump totalLen_; restore after padding.
        const std::uint64_t saved = totalLen_;
        update(&one, 1);
        while (bufLen_ != 56) update(&zero, 1);
        std::uint8_t len[8];
        for (int i = 0; i < 8; ++i) {
            len[i] = pBigEndianLength
                         ? static_cast<std::uint8_t>(bits >> (56 - 8 * i))
                         : static_cast<std::uint8_t>(bits >> (8 * i));
        }
        update(len, 8);
        totalLen_ = saved;
    }
    void resetBuffer() {
        bufLen_ = 0;
        totalLen_ = 0;
    }

    std::uint8_t buf_[64] = {};
    std::size_t bufLen_ = 0;
    std::uint64_t totalLen_ = 0;
};

// ----------------------------------------------------------------------------
// MD5 (RFC 1321)
// ----------------------------------------------------------------------------
class MD5 : public BlockHash64<MD5> {
public:
    using Digest = std::array<std::uint8_t, 16>;
    MD5() { reset(); }
    void reset() {
        resetBuffer();
        s_[0] = 0x67452301u;
        s_[1] = 0xefcdab89u;
        s_[2] = 0x98badcfeu;
        s_[3] = 0x10325476u;
    }
    Digest finish() {
        pad(false);
        Digest d{};
        for (int i = 0; i < 4; ++i)
            for (int b = 0; b < 4; ++b)
                d[i * 4 + b] = static_cast<std::uint8_t>(s_[i] >> (8 * b));
        reset();
        return d;
    }
    void block(const std::uint8_t* p) {
        static const std::uint32_t K[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
        static const int R[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                  5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                                  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
        std::uint32_t M[16];
        for (int i = 0; i < 16; ++i)
            M[i] = std::uint32_t(p[i * 4]) | (std::uint32_t(p[i * 4 + 1]) << 8) |
                   (std::uint32_t(p[i * 4 + 2]) << 16) | (std::uint32_t(p[i * 4 + 3]) << 24);
        std::uint32_t a = s_[0], b = s_[1], c = s_[2], d = s_[3];
        for (int i = 0; i < 64; ++i) {
            std::uint32_t f;
            int g;
            if (i < 16) { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
            else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
            else { f = c ^ (b | ~d); g = (7 * i) & 15; }
            std::uint32_t tmp = d;
            d = c;
            c = b;
            b = b + rotl32(a + f + K[i] + M[g], R[i]);
            a = tmp;
        }
        s_[0] += a; s_[1] += b; s_[2] += c; s_[3] += d;
    }

private:
    std::uint32_t s_[4];
};

// ----------------------------------------------------------------------------
// SHA-1 (FIPS 180-4)
// ----------------------------------------------------------------------------
class SHA1 : public BlockHash64<SHA1> {
public:
    using Digest = std::array<std::uint8_t, 20>;
    SHA1() { reset(); }
    void reset() {
        resetBuffer();
        s_[0] = 0x67452301u; s_[1] = 0xEFCDAB89u; s_[2] = 0x98BADCFEu;
        s_[3] = 0x10325476u; s_[4] = 0xC3D2E1F0u;
    }
    Digest finish() {
        pad(true);
        Digest d{};
        for (int i = 0; i < 5; ++i)
            for (int b = 0; b < 4; ++b)
                d[i * 4 + b] = static_cast<std::uint8_t>(s_[i] >> (24 - 8 * b));
        reset();
        return d;
    }
    void block(const std::uint8_t* p) {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = (std::uint32_t(p[i * 4]) << 24) | (std::uint32_t(p[i * 4 + 1]) << 16) |
                   (std::uint32_t(p[i * 4 + 2]) << 8) | std::uint32_t(p[i * 4 + 3]);
        for (int i = 16; i < 80; ++i) w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        std::uint32_t a = s_[0], b = s_[1], c = s_[2], d = s_[3], e = s_[4];
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            std::uint32_t t = rotl32(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rotl32(b, 30); b = a; a = t;
        }
        s_[0] += a; s_[1] += b; s_[2] += c; s_[3] += d; s_[4] += e;
    }

private:
    std::uint32_t s_[5];
};

// ----------------------------------------------------------------------------
// SHA-256 (FIPS 180-4)
// ----------------------------------------------------------------------------
class SHA256 : public BlockHash64<SHA256> {
public:
    using Digest = std::array<std::uint8_t, 32>;
    SHA256() { reset(); }
    void reset() {
        resetBuffer();
        static const std::uint32_t H0[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                            0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
        std::memcpy(s_, H0, sizeof(s_));
    }
    Digest finish() {
        pad(true);
        Digest d{};
        for (int i = 0; i < 8; ++i)
            for (int b = 0; b < 4; ++b)
                d[i * 4 + b] = static_cast<std::uint8_t>(s_[i] >> (24 - 8 * b));
        reset();
        return d;
    }
    void block(const std::uint8_t* p) {
        static const std::uint32_t K[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (std::uint32_t(p[i * 4]) << 24) | (std::uint32_t(p[i * 4 + 1]) << 16) |
                   (std::uint32_t(p[i * 4 + 2]) << 8) | std::uint32_t(p[i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = s_[0], b = s_[1], c = s_[2], d = s_[3];
        std::uint32_t e = s_[4], f = s_[5], g = s_[6], h = s_[7];
        for (int i = 0; i < 64; ++i) {
            std::uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            std::uint32_t ch = (e & f) ^ (~e & g);
            std::uint32_t t1 = h + S1 + ch + K[i] + w[i];
            std::uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            std::uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            std::uint32_t t2 = S0 + mj;
            h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        s_[0] += a; s_[1] += b; s_[2] += c; s_[3] += d;
        s_[4] += e; s_[5] += f; s_[6] += g; s_[7] += h;
    }

private:
    std::uint32_t s_[8];
};

inline std::string md5Text(const std::string& pData) {
    MD5 h;
    h.update(pData);
    return toHex(h.finish());
}
inline std::string sha1Text(const std::string& pData) {
    SHA1 h;
    h.update(pData);
    return toHex(h.finish());
}
inline std::string sha256Text(const std::string& pData) {
    SHA256 h;
    h.update(pData);
    return toHex(h.finish());
}

}  // namespace hashing

// ----------------------------------------------------------------------------
// HashingContext — Godot's streaming hashing object (core/crypto).
// ----------------------------------------------------------------------------
class HashingContext {
public:
    enum HashType { HASH_MD5, HASH_SHA1, HASH_SHA256 };
    enum Error { OK = 0, ERR_UNCONFIGURED, ERR_INVALID_PARAMETER };

    Error start(HashType pType) {
        type_ = pType;
        started_ = true;
        md5_.reset();
        sha1_.reset();
        sha256_.reset();
        return OK;
    }
    Error update(const std::uint8_t* pData, std::size_t pLen) {
        if (!started_) return ERR_UNCONFIGURED;
        if (!pData && pLen > 0) return ERR_INVALID_PARAMETER;
        switch (type_) {
            case HASH_MD5: md5_.update(pData, pLen); break;
            case HASH_SHA1: sha1_.update(pData, pLen); break;
            case HASH_SHA256: sha256_.update(pData, pLen); break;
        }
        return OK;
    }
    Error update(const std::vector<std::uint8_t>& pChunk) { return update(pChunk.data(), pChunk.size()); }
    // Returns the raw digest; empty when start() was never called.
    std::vector<std::uint8_t> finish() {
        if (!started_) return {};
        started_ = false;
        switch (type_) {
            case HASH_MD5: { auto d = md5_.finish(); return {d.begin(), d.end()}; }
            case HASH_SHA1: { auto d = sha1_.finish(); return {d.begin(), d.end()}; }
            case HASH_SHA256: { auto d = sha256_.finish(); return {d.begin(), d.end()}; }
        }
        return {};
    }
    bool isStarted() const { return started_; }
    static std::size_t digestSize(HashType pType) {
        return pType == HASH_MD5 ? 16 : (pType == HASH_SHA1 ? 20 : 32);
    }

private:
    HashType type_ = HASH_SHA256;
    bool started_ = false;
    hashing::MD5 md5_;
    hashing::SHA1 sha1_;
    hashing::SHA256 sha256_;
};

}  // namespace fm
