// ============================================================================
// FM Engine — Core: StringBuilder (ported from Godot
// core/string/string_builder.h, MIT)
// ----------------------------------------------------------------------------
// An efficient string builder that accumulates fragments lazily and
// concatenates them on demand, ported from Godot's StringBuilder,
// adapted to FM Engine.
//
//   StringBuilder — accumulates string fragments (std::string and
//                   C-strings) without repeated allocations, then
//                   concatenates them all at once in as_string().
//
// Design notes (from Godot):
//   - Stores fragments separately and concatenates lazily.
//   - Tracks total string length for pre-allocation.
//   - operator+ / operator+= for chaining.
//
// FM Engine adaptation:
//   - Uses std::string and std::vector instead of Godot's String
//     and LocalVector.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

class StringBuilder {
public:
    StringBuilder& append(const std::string& pString) {
        fragments_.push_back(pString);
        stringLength_ += pString.size();
        return *this;
    }

    StringBuilder& append(const char* pCString) {
        if (!pCString) return *this;
        std::string s(pCString);
        fragments_.push_back(s);
        stringLength_ += s.size();
        return *this;
    }

    StringBuilder& operator+(const std::string& pString) {
        return append(pString);
    }

    StringBuilder& operator+(const char* pCString) {
        return append(pCString);
    }

    StringBuilder& operator+=(const std::string& pString) {
        append(pString);
        return *this;
    }

    StringBuilder& operator+=(const char* pCString) {
        append(pCString);
        return *this;
    }

    int numStringsAppended() const { return static_cast<int>(fragments_.size()); }
    std::uint32_t getStringLength() const { return stringLength_; }

    std::string asString() const {
        std::string result;
        result.reserve(stringLength_);
        for (const auto& frag : fragments_) {
            result += frag;
        }
        return result;
    }

    operator std::string() const { return asString(); }

    std::string as_string() const { return asString(); }

private:
    std::uint32_t stringLength_ = 0;
    std::vector<std::string> fragments_;
};

}  // namespace fm
