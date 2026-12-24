// ============================================================================
// FM Engine — Core: Marshalls (ported from Godot core/io/marshalls.h, MIT)
// ----------------------------------------------------------------------------
// Binary encoding/decoding of primitive types, ported from Godot's
// Marshalls, adapted to FM Engine.
//
//   Marshalls  — provides little-endian encoding and decoding of:
//               - uint16, uint32, uint64
//               - float, double (via bit-cast)
//               - C-strings (null-terminated)
//               - vector3 to float32 array conversion
//
// Design notes (from Godot):
//   - All encode/decode is little-endian.
//   - Uses union-based bit-cast for float/double.
//   - encode_cstring copies the string + null terminator.
//
// FM Engine adaptation:
//   - Uses std::memcpy for float/double bit-cast (safer than union).
//   - Header-only static inline functions.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace fm {

// ---- Encoding ----

static inline unsigned int encodeUint16(std::uint16_t pUint, std::uint8_t* pArr) {
    for (int i = 0; i < 2; i++) {
        *pArr = pUint & 0xFF;
        pArr++;
        pUint >>= 8;
    }
    return sizeof(std::uint16_t);
}

static inline unsigned int encodeUint32(std::uint32_t pUint, std::uint8_t* pArr) {
    for (int i = 0; i < 4; i++) {
        *pArr = pUint & 0xFF;
        pArr++;
        pUint >>= 8;
    }
    return sizeof(std::uint32_t);
}

static inline unsigned int encodeUint64(std::uint64_t pUint, std::uint8_t* pArr) {
    for (int i = 0; i < 8; i++) {
        *pArr = pUint & 0xFF;
        pArr++;
        pUint >>= 8;
    }
    return sizeof(std::uint64_t);
}

static inline unsigned int encodeFloat(float pFloat, std::uint8_t* pArr) {
    std::uint32_t bits;
    std::memcpy(&bits, &pFloat, sizeof(bits));
    return encodeUint32(bits, pArr);
}

static inline unsigned int encodeDouble(double pDouble, std::uint8_t* pArr) {
    std::uint64_t bits;
    std::memcpy(&bits, &pDouble, sizeof(bits));
    return encodeUint64(bits, pArr);
}

static inline int encodeCString(const char* pString, std::uint8_t* pData) {
    int len = 0;
    while (*pString) {
        if (pData) {
            *pData = static_cast<std::uint8_t>(*pString);
            pData++;
        }
        pString++;
        len++;
    }
    if (pData) {
        *pData = 0;
    }
    return len + 1;
}

// ---- Decoding ----

static inline std::uint16_t decodeUint16(const std::uint8_t* pArr) {
    std::uint16_t u = 0;
    for (int i = 0; i < 2; i++) {
        std::uint16_t b = *pArr;
        b <<= (i * 8);
        u |= b;
        pArr++;
    }
    return u;
}

static inline std::uint32_t decodeUint32(const std::uint8_t* pArr) {
    std::uint32_t u = 0;
    for (int i = 0; i < 4; i++) {
        std::uint32_t b = *pArr;
        b <<= (i * 8);
        u |= b;
        pArr++;
    }
    return u;
}

static inline std::uint64_t decodeUint64(const std::uint8_t* pArr) {
    std::uint64_t u = 0;
    for (int i = 0; i < 8; i++) {
        std::uint64_t b = (*pArr) & 0xFF;
        b <<= (i * 8);
        u |= b;
        pArr++;
    }
    return u;
}

static inline float decodeFloat(const std::uint8_t* pArr) {
    std::uint32_t bits = decodeUint32(pArr);
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

static inline double decodeDouble(const std::uint8_t* pArr) {
    std::uint64_t bits = decodeUint64(pArr);
    double d;
    std::memcpy(&d, &bits, sizeof(d));
    return d;
}

// ---- Vector3 to float32 array ----

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3() = default;
    Vec3(float px, float py, float pz) : x(px), y(py), z(pz) {}
};

static inline std::vector<float> vector3ToFloat32Array(const Vec3* pVecs, std::size_t pCount) {
    std::vector<float> result(pCount * 3);
    for (std::size_t i = 0; i < pCount; ++i) {
        result[i * 3 + 0] = pVecs[i].x;
        result[i * 3 + 1] = pVecs[i].y;
        result[i * 3 + 2] = pVecs[i].z;
    }
    return result;
}

}  // namespace fm
