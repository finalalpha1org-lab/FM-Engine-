// ============================================================================
// FM Engine — Core: PackedArrays (ported from Godot core/typedefs.h, MIT)
// ----------------------------------------------------------------------------
// Contiguous array types for bytes, ints, and strings, ported from
// Godot's PackedByteArray, PackedInt32Array, and PackedStringArray,
// adapted to FM Engine.
//
//   PackedByteArray     — a contiguous buffer of bytes (uint8_t).
//   PackedInt32Array    — a contiguous buffer of 32-bit integers.
//   PackedStringArray   — a contiguous array of strings.
//
// Design notes (from Godot):
//   - Contiguous memory layout (cache-friendly, SIMD-friendly).
//   - Supports append, insert, erase, duplicate, slice, sort.
//   - PackedByteArray supports byte-level access and hex encoding.
//
// FM Engine adaptation:
//   - Uses std::vector as the backing store.
//   - Provides the Godot-style API surface.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// PackedByteArray
// ============================================================================
class PackedByteArray {
public:
    PackedByteArray() = default;
    PackedByteArray(std::initializer_list<std::uint8_t> pInit) : data_(pInit) {}
    PackedByteArray(const std::uint8_t* pData, std::size_t pSize)
        : data_(pData, pData + pSize) {}
    template <typename It>
    PackedByteArray(It pBegin, It pEnd) : data_(pBegin, pEnd) {}

    int size() const { return static_cast<int>(data_.size()); }
    bool is_empty() const { return data_.empty(); }
    void clear() { data_.clear(); }
    void resize(int pSize) { data_.resize(pSize); }
    void reserve(int pCapacity) { data_.reserve(pCapacity); }

    std::uint8_t operator[](int pIndex) const { return data_[pIndex]; }
    std::uint8_t& operator[](int pIndex) { return data_[pIndex]; }
    const std::uint8_t* data() const { return data_.data(); }
    std::uint8_t* data() { return data_.data(); }

    void append(std::uint8_t pValue) { data_.push_back(pValue); }
    void append(const PackedByteArray& pOther) {
        data_.insert(data_.end(), pOther.data_.begin(), pOther.data_.end());
    }
    void insert(int pIndex, std::uint8_t pValue) {
        data_.insert(data_.begin() + pIndex, pValue);
    }
    void erase(int pIndex, int pCount = 1) {
        data_.erase(data_.begin() + pIndex, data_.begin() + pIndex + pCount);
    }

    PackedByteArray duplicate() const { return *this; }
    PackedByteArray slice(int pBegin, int pEnd = -1) const {
        if (pEnd < 0) pEnd = size();
        return PackedByteArray(data_.begin() + pBegin, data_.begin() + pEnd);
    }
    void sort() { std::sort(data_.begin(), data_.end()); }

    std::string toHex() const {
        static const char hex[] = "0123456789abcdef";
        std::string out;
        out.reserve(data_.size() * 2);
        for (std::uint8_t b : data_) {
            out.push_back(hex[b >> 4]);
            out.push_back(hex[b & 0x0F]);
        }
        return out;
    }

    bool operator==(const PackedByteArray& pOther) const { return data_ == pOther.data_; }
    bool operator!=(const PackedByteArray& pOther) const { return data_ != pOther.data_; }

private:
    std::vector<std::uint8_t> data_;
};

// ============================================================================
// PackedInt32Array
// ============================================================================
class PackedInt32Array {
public:
    PackedInt32Array() = default;
    PackedInt32Array(std::initializer_list<std::int32_t> pInit) : data_(pInit) {}
    template <typename It>
    PackedInt32Array(It pBegin, It pEnd) : data_(pBegin, pEnd) {}

    int size() const { return static_cast<int>(data_.size()); }
    bool is_empty() const { return data_.empty(); }
    void clear() { data_.clear(); }
    void resize(int pSize) { data_.resize(pSize); }
    void reserve(int pCapacity) { data_.reserve(pCapacity); }

    std::int32_t operator[](int pIndex) const { return data_[pIndex]; }
    std::int32_t& operator[](int pIndex) { return data_[pIndex]; }
    const std::int32_t* data() const { return data_.data(); }
    std::int32_t* data() { return data_.data(); }

    void append(std::int32_t pValue) { data_.push_back(pValue); }
    void append(const PackedInt32Array& pOther) {
        data_.insert(data_.end(), pOther.data_.begin(), pOther.data_.end());
    }
    void insert(int pIndex, std::int32_t pValue) {
        data_.insert(data_.begin() + pIndex, pValue);
    }
    void erase(int pIndex, int pCount = 1) {
        data_.erase(data_.begin() + pIndex, data_.begin() + pIndex + pCount);
    }

    PackedInt32Array duplicate() const { return *this; }
    PackedInt32Array slice(int pBegin, int pEnd = -1) const {
        if (pEnd < 0) pEnd = size();
        return PackedInt32Array(data_.begin() + pBegin, data_.begin() + pEnd);
    }
    void sort() { std::sort(data_.begin(), data_.end()); }

    bool operator==(const PackedInt32Array& pOther) const { return data_ == pOther.data_; }
    bool operator!=(const PackedInt32Array& pOther) const { return data_ != pOther.data_; }

private:
    std::vector<std::int32_t> data_;
};

// ============================================================================
// PackedStringArray
// ============================================================================
class PackedStringArray {
public:
    PackedStringArray() = default;
    PackedStringArray(std::initializer_list<std::string> pInit) : data_(pInit) {}
    template <typename It>
    PackedStringArray(It pBegin, It pEnd) : data_(pBegin, pEnd) {}

    int size() const { return static_cast<int>(data_.size()); }
    bool is_empty() const { return data_.empty(); }
    void clear() { data_.clear(); }
    void resize(int pSize) { data_.resize(pSize); }
    void reserve(int pCapacity) { data_.reserve(pCapacity); }

    const std::string& operator[](int pIndex) const { return data_[pIndex]; }
    std::string& operator[](int pIndex) { return data_[pIndex]; }
    const std::string* data() const { return data_.data(); }

    void append(const std::string& pValue) { data_.push_back(pValue); }
    void append(const PackedStringArray& pOther) {
        data_.insert(data_.end(), pOther.data_.begin(), pOther.data_.end());
    }
    void insert(int pIndex, const std::string& pValue) {
        data_.insert(data_.begin() + pIndex, pValue);
    }
    void erase(int pIndex, int pCount = 1) {
        data_.erase(data_.begin() + pIndex, data_.begin() + pIndex + pCount);
    }

    PackedStringArray duplicate() const { return *this; }
    PackedStringArray slice(int pBegin, int pEnd = -1) const {
        if (pEnd < 0) pEnd = size();
        return PackedStringArray(data_.begin() + pBegin, data_.begin() + pEnd);
    }
    void sort() { std::sort(data_.begin(), data_.end()); }

    bool contains(const std::string& pValue) const {
        return std::find(data_.begin(), data_.end(), pValue) != data_.end();
    }
    int find(const std::string& pValue, int pFrom = 0) const {
        auto it = std::find(data_.begin() + pFrom, data_.end(), pValue);
        return it != data_.end() ? static_cast<int>(it - data_.begin()) : -1;
    }

    bool operator==(const PackedStringArray& pOther) const { return data_ == pOther.data_; }
    bool operator!=(const PackedStringArray& pOther) const { return data_ != pOther.data_; }

private:
    std::vector<std::string> data_;
};

}  // namespace fm
