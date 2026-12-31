// ============================================================================
// FM Engine — non-throwing, locale-independent number parsing
// ----------------------------------------------------------------------------
// The Wasm build is compiled without C++ exceptions, so any `throw` reached at
// run time aborts the module (audit finding A-01: a 400-digit FM Script
// literal made std::stof throw std::out_of_range and trapped the editor).
// These helpers replace std::stof / std::stod / std::stoll on user-controlled
// text. They never throw, ignore the C locale (a ',' decimal separator set by
// a desktop toolkit cannot change results) and report *why* parsing failed so
// callers can surface an exact error.
//
// Accepted syntax: [-|+]digits[.digits][(e|E)[+|-]digits] — the caller's
// lexer decides which subset is legal; these functions validate the full
// string and reject trailing garbage.
//
// Range semantics (match IEEE / strtod rounding, not std::sto* exceptions):
//   * overflow  (|value| > max finite)  -> NumberParseResult::OutOfRange
//   * underflow (|value| < min subnormal) -> success, value rounds to +-0
// ============================================================================
#pragma once

#include <charconv>
#include <cstdint>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace fm {

enum class NumberParseResult { Ok, Invalid, OutOfRange };

namespace detail {

// Decimal exponent of the leading significant digit ("123.4" -> 2,
// "0.004" -> -3, "1e5" -> 5). Returns false when the mantissa is all zeros.
// Used only to tell overflow from underflow after a range error, where the
// magnitude is always far from 10^0, so the estimate is unambiguous.
inline bool leadingDecimalExponent(std::string_view s, long long& exp10) {
    std::size_t i = 0;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
    long long intDigits = 0;
    bool seenNonZero = false;
    long long leadingFracZeros = 0;
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
        if (s[i] != '0') seenNonZero = true;
        if (seenNonZero) ++intDigits;
    }
    if (i < s.size() && s[i] == '.') {
        ++i;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
            if (seenNonZero) continue;
            if (s[i] == '0') ++leadingFracZeros;
            else seenNonZero = true;
        }
    }
    if (!seenNonZero) return false;
    long long e = intDigits > 0 ? intDigits - 1 : -(leadingFracZeros + 1);
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        bool neg = false;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) neg = s[i++] == '-';
        long long x = 0;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i)
            if (x < 1000000000LL) x = x * 10 + (s[i] - '0');  // saturate
        e += neg ? -x : x;
    }
    exp10 = e;
    return true;
}

inline bool validFloatSyntax(std::string_view s) {
    std::size_t i = 0;
    if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
    std::size_t digits = 0;
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) ++digits;
    if (i < s.size() && s[i] == '.') {
        ++i;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) ++digits;
    }
    if (digits == 0) return false;
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
        ++i;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
        std::size_t expDigits = 0;
        for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) ++expDigits;
        if (expDigits == 0) return false;
    }
    return i == s.size();
}

template <typename T>
NumberParseResult parseFloating(std::string_view s, T& out) {
    static_assert(std::is_floating_point_v<T>);
    if (!validFloatSyntax(s)) return NumberParseResult::Invalid;
    const bool negative = !s.empty() && s[0] == '-';
    // std::from_chars rejects a leading '+'.
    std::string_view body = (!s.empty() && s[0] == '+') ? s.substr(1) : s;
    T value{};
    bool rangeError = false;
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
    auto r = std::from_chars(body.data(), body.data() + body.size(), value, std::chars_format::general);
    if (r.ec == std::errc::result_out_of_range) rangeError = true;
    else if (r.ec != std::errc() || r.ptr != body.data() + body.size()) return NumberParseResult::Invalid;
#else
    // Standard libraries without floating-point from_chars (older libc++):
    // classic-locale stream extraction, which sets failbit on range errors.
    std::istringstream in{std::string(body)};
    in.imbue(std::locale::classic());
    in >> value;
    if (in.fail()) rangeError = true;  // syntax was validated above
    else if (in.peek() != std::char_traits<char>::eof()) return NumberParseResult::Invalid;
#endif
    if (rangeError) {
        long long e10 = 0;
        if (!leadingDecimalExponent(s, e10) || e10 < 0) {  // underflow -> signed zero
            out = negative ? -T(0) : T(0);
            return NumberParseResult::Ok;
        }
        return NumberParseResult::OutOfRange;
    }
    if (!(value == value) || value > std::numeric_limits<T>::max() || value < -std::numeric_limits<T>::max())
        return NumberParseResult::OutOfRange;
    out = value;
    return NumberParseResult::Ok;
}

}  // namespace detail

inline NumberParseResult parseFloat(std::string_view s, float& out) { return detail::parseFloating(s, out); }
inline NumberParseResult parseDouble(std::string_view s, double& out) { return detail::parseFloating(s, out); }

// Base-10 signed 64-bit integer ([-|+]digits only).
inline NumberParseResult parseInt64(std::string_view s, long long& out) {
    std::string_view body = (!s.empty() && s[0] == '+') ? s.substr(1) : s;
    if (body.empty() || (body[0] == '-' && body.size() == 1)) return NumberParseResult::Invalid;
    long long v = 0;
    auto r = std::from_chars(body.data(), body.data() + body.size(), v, 10);
    if (r.ec == std::errc::result_out_of_range) return NumberParseResult::OutOfRange;
    if (r.ec != std::errc() || r.ptr != body.data() + body.size()) return NumberParseResult::Invalid;
    out = v;
    return NumberParseResult::Ok;
}

// Same, after trimming ASCII whitespace (config files / key=value maps).
inline std::string_view trimNumberText(std::string_view s) {
    const char* ws = " \t\r\n\f\v";
    const auto b = s.find_first_not_of(ws);
    if (b == std::string_view::npos) return {};
    return s.substr(b, s.find_last_not_of(ws) - b + 1);
}

// Short, printable excerpt of a literal for error messages.
inline std::string numberExcerpt(std::string_view s, std::size_t max = 24) {
    if (s.size() <= max) return std::string(s);
    return std::string(s.substr(0, max)) + "... (" + std::to_string(s.size()) + " characters)";
}

}  // namespace fm
