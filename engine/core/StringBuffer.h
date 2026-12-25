// ============================================================================
// FM Engine — Core: StringBuffer (ported from Godot
// core/string/string_buffer.h, MIT)
// ----------------------------------------------------------------------------
// A small buffer for building strings with a short-buffer fast path,
// ported from Godot's StringBuffer, adapted to FM Engine.
//
//   StringBuffer  — accumulates characters into a fixed-size short
//                   buffer (default 64) and falls back to a heap-
//                   allocated string when the buffer overflows.
//                   Supports append of chars, C-strings, and
//                   converting the result to double/int.
//
// Design notes (from Godot):
//   - Short buffer avoids heap allocation for small strings.
//   - reserve() grows the buffer to the next power of 2 when needed.
//   - as_double / as_int convert the accumulated content.
//
// FM Engine adaptation:
//   - Uses std::string for the long buffer.
//   - Uses char32_t for character storage (UTF-32, same as Godot).
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fm {

template <int SHORT_BUFFER_SIZE = 64>
class StringBuffer {
public:
    StringBuffer() = default;

    StringBuffer& append(char32_t pChar) {
        reserve(static_cast<int>(stringLength_) + 2);
        ptr()[stringLength_++] = pChar;
        return *this;
    }

    StringBuffer& append(const std::string& pString) {
        for (char32_t c : pString) {
            append(c);
        }
        return *this;
    }

    StringBuffer& append(const char* pStr) {
        if (!pStr) return *this;
        int len = static_cast<int>(std::strlen(pStr));
        reserve(static_cast<int>(stringLength_) + len + 1);
        char32_t* buf = ptr();
        for (int i = 0; i < len; ++i) {
            buf[stringLength_++] = static_cast<char32_t>(pStr[i]);
        }
        return *this;
    }

    StringBuffer& append(const char32_t* pStr, int pClipToLen = -1) {
        if (!pStr) return *this;
        int len = 0;
        while ((pClipToLen < 0 || len < pClipToLen) && pStr[len]) {
            ++len;
        }
        reserve(static_cast<int>(stringLength_) + len + 1);
        std::memcpy(ptr() + stringLength_, pStr, static_cast<std::size_t>(len) * sizeof(char32_t));
        stringLength_ += len;
        return *this;
    }

    void operator+=(char32_t pChar) { append(pChar); }
    void operator+=(const std::string& pString) { append(pString); }
    void operator+=(const char* pStr) { append(pStr); }
    void operator+=(const char32_t* pStr) { append(pStr); }

    StringBuffer& reserve(int pSize) {
        if (pSize <= SHORT_BUFFER_SIZE || pSize <= static_cast<int>(longBuffer_.size())) {
            return *this;
        }
        bool needCopy = stringLength_ > 0 && longBuffer_.empty();
        longBuffer_.resize(nextPowerOf2(static_cast<std::uint32_t>(pSize)));
        if (needCopy) {
            std::memcpy(longBuffer_.data(), shortBuffer_,
                        static_cast<std::size_t>(stringLength_) * sizeof(char32_t));
        }
        return *this;
    }

    int length() const { return static_cast<int>(stringLength_); }

    std::string asString() {
        ptr()[stringLength_] = 0;
        std::string result;
        result.reserve(static_cast<std::size_t>(stringLength_));
        for (std::uint32_t i = 0; i < stringLength_; ++i) {
            result.push_back(static_cast<char>(ptr()[i]));
        }
        return result;
    }

    double asDouble() {
        std::string s = asString();
        return std::stod(s);
    }

    std::int64_t asInt() {
        std::string s = asString();
        return std::stoll(s);
    }

    operator std::string() { return asString(); }

private:
    static std::uint32_t nextPowerOf2(std::uint32_t pValue) {
        pValue--;
        pValue |= pValue >> 1;
        pValue |= pValue >> 2;
        pValue |= pValue >> 4;
        pValue |= pValue >> 8;
        pValue |= pValue >> 16;
        pValue++;
        return pValue;
    }

    char32_t* ptr() {
        return longBuffer_.empty() ? shortBuffer_ : longBuffer_.data();
    }

    char32_t shortBuffer_[SHORT_BUFFER_SIZE];
    std::vector<char32_t> longBuffer_;
    std::uint32_t stringLength_ = 0;
};

}  // namespace fm
