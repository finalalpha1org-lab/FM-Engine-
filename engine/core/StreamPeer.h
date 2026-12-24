// ============================================================================
// FM Engine — Core: StreamPeer (ported from Godot core/io/stream_peer.h, MIT)
// ----------------------------------------------------------------------------
// A stream-based data peer for network/serial communication, ported
// from Godot's StreamPeer, adapted to FM Engine.
//
//   StreamPeer       — abstract base with typed put/get helpers
//                      (put_u8, put_u16, put_u32, put_float, etc.)
//   StreamPeerBuffer — in-memory buffer implementation for testing
//                      and buffering.
//
// Design notes (from Godot):
//   - Abstract put_data/get_data/put_partial_data/get_partial_data.
//   - Typed put/get helpers that respect endianness setting.
//   - StreamPeerBuffer is a simple in-memory ring buffer.
//
// FM Engine adaptation:
//   - Uses std::vector instead of Godot's Vector.
//   - Uses fm::Error enum from ErrorList.h.
//   - No RefCounted dependency.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/ErrorList.h>

#include <cstdint>
#include <cstring>
#include <vector>

namespace fm {

class StreamPeer {
public:
    virtual ~StreamPeer() = default;

    virtual Error putData(const std::uint8_t* pData, int pBytes) = 0;
    virtual Error putPartialData(const std::uint8_t* pData, int pBytes, int& rSent) = 0;
    virtual Error getData(std::uint8_t* pBuffer, int pBytes) = 0;
    virtual Error getPartialData(std::uint8_t* pBuffer, int pBytes, int& rReceived) = 0;
    virtual int getAvailableBytes() const = 0;

    void setBigEndian(bool pBigEndian) { bigEndian_ = pBigEndian; }
    bool isBigEndianEnabled() const { return bigEndian_; }

    void put8(std::int8_t pVal);
    void putU8(std::uint8_t pVal);
    void put16(std::int16_t pVal);
    void putU16(std::uint16_t pVal);
    void put32(std::int32_t pVal);
    void putU32(std::uint32_t pVal);
    void put64(std::int64_t pVal);
    void putU64(std::uint64_t pVal);
    void putFloat(float pVal);
    void putDouble(double pVal);
    void putString(const std::string& pString);

    std::uint8_t getU8();
    std::int8_t get8();
    std::uint16_t getU16();
    std::int16_t get16();
    std::uint32_t getU32();
    std::int32_t get32();
    std::uint64_t getU64();
    std::int64_t get64();
    float getFloat();
    double getDouble();
    std::string getString(int pBytes = -1);

protected:
    bool bigEndian_ = false;
};

class StreamPeerBuffer : public StreamPeer {
public:
    Error putData(const std::uint8_t* pData, int pBytes) override {
        if (pBytes <= 0) return OK;
        const auto* src = reinterpret_cast<const char*>(pData);
        data_.insert(data_.end(), src, src + pBytes);
        return OK;
    }

    Error putPartialData(const std::uint8_t* pData, int pBytes, int& rSent) override {
        putData(pData, pBytes);
        rSent = pBytes;
        return OK;
    }

    Error getData(std::uint8_t* pBuffer, int pBytes) override {
        if (pBytes <= 0) return OK;
        if (static_cast<int>(data_.size() - pos_) < pBytes) {
            return ERR_FILE_EOF;
        }
        std::copy(data_.begin() + pos_, data_.begin() + pos_ + pBytes, pBuffer);
        pos_ += pBytes;
        return OK;
    }

    Error getPartialData(std::uint8_t* pBuffer, int pBytes, int& rReceived) override {
        int available = static_cast<int>(data_.size() - pos_);
        rReceived = (pBytes < available) ? pBytes : available;
        if (rReceived <= 0) return ERR_FILE_EOF;
        std::copy(data_.begin() + pos_, data_.begin() + pos_ + rReceived, pBuffer);
        pos_ += rReceived;
        return OK;
    }

    int getAvailableBytes() const override {
        return static_cast<int>(data_.size() - pos_);
    }

    void seek(int pPos) { pos_ = (pPos >= 0 && pPos <= static_cast<int>(data_.size())) ? pPos : 0; }
    int getSize() const { return static_cast<int>(data_.size()); }
    int getPosition() const { return pos_; }
    void resize(int pSize) { data_.resize(pSize); }

    void clear() { data_.clear(); pos_ = 0; }

private:
    std::vector<std::uint8_t> data_;
    int pos_ = 0;
};

// ---- Typed put/get implementations ----

inline void StreamPeer::put8(std::int8_t pVal) {
    putU8(static_cast<std::uint8_t>(pVal));
}

inline void StreamPeer::putU8(std::uint8_t pVal) {
    putData(&pVal, 1);
}

inline void StreamPeer::put16(std::int16_t pVal) {
    putU16(static_cast<std::uint16_t>(pVal));
}

inline void StreamPeer::putU16(std::uint16_t pVal) {
    std::uint8_t buf[2];
    if (bigEndian_) {
        buf[0] = static_cast<std::uint8_t>((pVal >> 8) & 0xFF);
        buf[1] = static_cast<std::uint8_t>(pVal & 0xFF);
    } else {
        buf[0] = static_cast<std::uint8_t>(pVal & 0xFF);
        buf[1] = static_cast<std::uint8_t>((pVal >> 8) & 0xFF);
    }
    putData(buf, 2);
}

inline void StreamPeer::put32(std::int32_t pVal) {
    putU32(static_cast<std::uint32_t>(pVal));
}

inline void StreamPeer::putU32(std::uint32_t pVal) {
    std::uint8_t buf[4];
    if (bigEndian_) {
        for (int i = 0; i < 4; ++i) buf[i] = static_cast<std::uint8_t>((pVal >> (24 - i * 8)) & 0xFF);
    } else {
        for (int i = 0; i < 4; ++i) buf[i] = static_cast<std::uint8_t>((pVal >> (i * 8)) & 0xFF);
    }
    putData(buf, 4);
}

inline void StreamPeer::put64(std::int64_t pVal) {
    putU64(static_cast<std::uint64_t>(pVal));
}

inline void StreamPeer::putU64(std::uint64_t pVal) {
    std::uint8_t buf[8];
    if (bigEndian_) {
        for (int i = 0; i < 8; ++i) buf[i] = static_cast<std::uint8_t>((pVal >> (56 - i * 8)) & 0xFF);
    } else {
        for (int i = 0; i < 8; ++i) buf[i] = static_cast<std::uint8_t>((pVal >> (i * 8)) & 0xFF);
    }
    putData(buf, 8);
}

inline void StreamPeer::putFloat(float pVal) {
    std::uint32_t bits;
    std::memcpy(&bits, &pVal, sizeof(bits));
    putU32(bits);
}

inline void StreamPeer::putDouble(double pVal) {
    std::uint64_t bits;
    std::memcpy(&bits, &pVal, sizeof(bits));
    putU64(bits);
}

inline void StreamPeer::putString(const std::string& pString) {
    putU32(static_cast<std::uint32_t>(pString.size()));
    if (!pString.empty()) {
        putData(reinterpret_cast<const std::uint8_t*>(pString.data()),
                static_cast<int>(pString.size()));
    }
}

inline std::uint8_t StreamPeer::getU8() {
    std::uint8_t val;
    if (getData(&val, 1) != OK) return 0;
    return val;
}

inline std::int8_t StreamPeer::get8() {
    return static_cast<std::int8_t>(getU8());
}

inline std::uint16_t StreamPeer::getU16() {
    std::uint8_t buf[2];
    if (getData(buf, 2) != OK) return 0;
    if (bigEndian_) {
        return (static_cast<std::uint16_t>(buf[0]) << 8) | buf[1];
    } else {
        return (static_cast<std::uint16_t>(buf[1]) << 8) | buf[0];
    }
}

inline std::int16_t StreamPeer::get16() {
    return static_cast<std::int16_t>(getU16());
}

inline std::uint32_t StreamPeer::getU32() {
    std::uint8_t buf[4];
    if (getData(buf, 4) != OK) return 0;
    if (bigEndian_) {
        return (static_cast<std::uint32_t>(buf[0]) << 24) |
               (static_cast<std::uint32_t>(buf[1]) << 16) |
               (static_cast<std::uint32_t>(buf[2]) << 8) |
               static_cast<std::uint32_t>(buf[3]);
    } else {
        return (static_cast<std::uint32_t>(buf[3]) << 24) |
               (static_cast<std::uint32_t>(buf[2]) << 16) |
               (static_cast<std::uint32_t>(buf[1]) << 8) |
               static_cast<std::uint32_t>(buf[0]);
    }
}

inline std::int32_t StreamPeer::get32() {
    return static_cast<std::int32_t>(getU32());
}

inline std::uint64_t StreamPeer::getU64() {
    std::uint8_t buf[8];
    if (getData(buf, 8) != OK) return 0;
    if (bigEndian_) {
        std::uint64_t val = 0;
        for (int i = 0; i < 8; ++i) val = (val << 8) | buf[i];
        return val;
    } else {
        std::uint64_t val = 0;
        for (int i = 7; i >= 0; --i) val = (val << 8) | buf[i];
        return val;
    }
}

inline std::int64_t StreamPeer::get64() {
    return static_cast<std::int64_t>(getU64());
}

inline float StreamPeer::getFloat() {
    std::uint32_t bits = getU32();
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

inline double StreamPeer::getDouble() {
    std::uint64_t bits = getU64();
    double d;
    std::memcpy(&d, &bits, sizeof(d));
    return d;
}

inline std::string StreamPeer::getString(int pBytes) {
    std::uint32_t len = getU32();
    if (pBytes > 0 && static_cast<std::uint32_t>(pBytes) < len) {
        len = static_cast<std::uint32_t>(pBytes);
    }
    if (len == 0) return "";
    std::vector<std::uint8_t> buf(len);
    if (getData(buf.data(), static_cast<int>(len)) != OK) return "";
    return std::string(reinterpret_cast<char*>(buf.data()), len);
}

}  // namespace fm
