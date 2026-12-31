// ============================================================================
// FM Engine — JSON (ported from nlohmann/json concepts, MIT licensed)
// ----------------------------------------------------------------------------
// A compact JSON parser and serializer for FM Engine.
// Used for asset manifests, scene serialization, and configuration.
//
// Inspired by nlohmann/json (https://github.com/nlohmann/json, MIT)
// but implemented as a focused, header-only value type with:
//   * All JSON types: null, bool, number (int/double), string, array, object
//   * Recursive parsing with error reporting
//   * Serialization with formatting options
//   * Type-safe accessors
// ============================================================================
#pragma once

#include "NumberParse.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_map>
#include <variant>
#include <sstream>
#include <cmath>

namespace fm {

class JSONValue;

// Ordered map for JSON objects (preserves insertion order).
using JSONObject = std::vector<std::pair<std::string, JSONValue>>;

class JSONValue {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    JSONValue() : type_(Type::Null) {}
    JSONValue(std::nullptr_t) : type_(Type::Null) {}
    JSONValue(bool v) : type_(Type::Bool), bool_(v) {}
    JSONValue(int v) : type_(Type::Number), num_(v) {}
    // On wasm32 (ILP32), int64_t == long long, so only one constructor is
    // needed. On LP64, int64_t == long and falls through to the double
    // constructor — no conflict either way.
    JSONValue(long long v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    JSONValue(double v) : type_(Type::Number), num_(v) {}
    JSONValue(const char* v) : type_(Type::String), str_(v) {}
    JSONValue(std::string v) : type_(Type::String), str_(std::move(v)) {}
    JSONValue(std::vector<JSONValue> v)
        : type_(Type::Array), arr_(std::move(v)) {}
    JSONValue(JSONObject v)
        : type_(Type::Object), obj_(std::move(v)) {}

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool is_bool() const { return type_ == Type::Bool; }
    bool is_number() const { return type_ == Type::Number; }
    bool is_string() const { return type_ == Type::String; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_object() const { return type_ == Type::Object; }

    // Accessors.
    bool as_bool() const { return bool_; }
    double as_double() const { return num_; }
    // Saturating: a float -> int cast of an out-of-range or NaN double is
    // undefined behaviour in C++ (x86 yields INT_MIN, Wasm may trap), and any
    // file / UI field can hold 1e300. NaN -> 0, +-inf / huge -> the limits.
    int as_int() const {
        if (!(num_ == num_)) return 0;
        if (num_ >= 2147483647.0) return 2147483647;
        if (num_ <= -2147483648.0) return -2147483647 - 1;
        return static_cast<int>(num_);
    }
    std::int64_t as_int64() const {
        if (!(num_ == num_)) return 0;
        if (num_ >= 9223372036854775807.0) return INT64_MAX;
        if (num_ <= -9223372036854775808.0) return INT64_MIN;
        return static_cast<std::int64_t>(num_);
    }
    const std::string& as_string() const { return str_; }

    // Array access.
    const std::vector<JSONValue>& as_array() const { return arr_; }
    std::vector<JSONValue>& as_array() { return arr_; }
    std::size_t size() const {
        if (type_ == Type::Array) return arr_.size();
        if (type_ == Type::Object) return obj_.size();
        return 0;
    }

    // Object access.
    const JSONObject& as_object() const { return obj_; }
    JSONObject& as_object() { return obj_; }

    // Object member access by key.
    const JSONValue* find(const std::string& key) const {
        if (type_ != Type::Object) return nullptr;
        for (const auto& [k, v] : obj_) {
            if (k == key) return &v;
        }
        return nullptr;
    }

    JSONValue* find(const std::string& key) {
        if (type_ != Type::Object) return nullptr;
        for (auto& [k, v] : obj_) {
            if (k == key) return &v;
        }
        return nullptr;
    }

    // Convenience: get a member with a default.
    template <typename T>
    T get(const std::string& key, const T& defaultVal) const {
        const JSONValue* v = find(key);
        if (!v || v->is_null()) return defaultVal;
        if constexpr (std::is_same_v<T, bool>) {
            return v->is_bool() ? v->as_bool() : defaultVal;
        } else if constexpr (std::is_same_v<T, int>) {
            return v->is_number() ? v->as_int() : defaultVal;
        } else if constexpr (std::is_same_v<T, double>) {
            return v->is_number() ? v->as_double() : defaultVal;
        } else if constexpr (std::is_same_v<T, std::string>) {
            return v->is_string() ? v->as_string() : defaultVal;
        }
        return defaultVal;
    }

    // Object member insertion.
    void set(const std::string& key, JSONValue val) {
        if (type_ != Type::Object) {
            type_ = Type::Object;
            obj_.clear();
        }
        // Remove existing key if present.
        for (auto it = obj_.begin(); it != obj_.end(); ++it) {
            if (it->first == key) {
                it->second = std::move(val);
                return;
            }
        }
        obj_.emplace_back(key, std::move(val));
    }

    // Array push_back.
    void push_back(JSONValue val) {
        if (type_ != Type::Array) {
            type_ = Type::Array;
            arr_.clear();
        }
        arr_.push_back(std::move(val));
    }

    // Serialization.
    std::string dump(int indent = -1) const;

    // Parsing.
    static bool parse(const std::string& text, JSONValue& out,
                      std::string* error = nullptr);
    static bool parse(const char* text, std::size_t len, JSONValue& out,
                      std::string* error = nullptr);

private:
    Type type_;
    bool bool_ = false;
    double num_ = 0.0;
    std::string str_;
    std::vector<JSONValue> arr_;
    JSONObject obj_;

    // Serialization helpers.
    void dumpTo(std::ostream& os, int indent, int depth) const;
    static void escapeString(const std::string& s, std::ostream& os);
};

// ============================================================================
// Serialization
// ============================================================================

inline void JSONValue::escapeString(const std::string& s, std::ostream& os) {
    os << '"';
    for (char c : s) {
        switch (c) {
            case '"': os << "\\\""; break;
            case '\\': os << "\\\\"; break;
            case '\b': os << "\\b"; break;
            case '\f': os << "\\f"; break;
            case '\n': os << "\\n"; break;
            case '\r': os << "\\r"; break;
            case '\t': os << "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    os << "\\u" << std::hex << std::uppercase
                       << static_cast<int>(static_cast<unsigned char>(c))
                       << std::dec << std::nouppercase;
                } else {
                    os << c;
                }
        }
    }
    os << '"';
}

inline void JSONValue::dumpTo(std::ostream& os, int indent, int depth) const {
    if (indent < 0) indent = -1;

    // Null.
    if (type_ == Type::Null) {
        os << "null";
        return;
    }
    // Bool.
    if (type_ == Type::Bool) {
        os << (bool_ ? "true" : "false");
        return;
    }
    // Number.
    if (type_ == Type::Number) {
        // NaN / inf are not JSON; emit null like JSON.stringify so the
        // output always re-parses.
        if (!(num_ - num_ == 0.0)) {
            os << "null";
            return;
        }
        // Range test first: casting 1e300 to int64 is UB.
        if (std::fabs(num_) < 9.2e18 &&
            num_ == static_cast<double>(static_cast<std::int64_t>(num_))) {
            os << static_cast<std::int64_t>(num_);
        } else {
            os << num_;
        }
        return;
    }
    // String.
    if (type_ == Type::String) {
        escapeString(str_, os);
        return;
    }
    // Array.
    if (type_ == Type::Array) {
        if (arr_.empty()) {
            os << "[]";
            return;
        }
        os << '[';
        for (std::size_t i = 0; i < arr_.size(); ++i) {
            if (i > 0) os << ',';
            if (indent >= 0) {
                os << '\n';
                for (int d = 0; d < indent * (depth + 1); ++d) os << ' ';
            }
            arr_[i].dumpTo(os, indent, depth + 1);
        }
        if (indent >= 0) {
            os << '\n';
            for (int d = 0; d < indent * depth; ++d) os << ' ';
        }
        os << ']';
        return;
    }
    // Object.
    if (type_ == Type::Object) {
        if (obj_.empty()) {
            os << "{}";
            return;
        }
        os << '{';
        for (std::size_t i = 0; i < obj_.size(); ++i) {
            if (i > 0) os << ',';
            if (indent >= 0) {
                os << '\n';
                for (int d = 0; d < indent * (depth + 1); ++d) os << ' ';
            }
            escapeString(obj_[i].first, os);
            os << (indent >= 0 ? ": " : ":");
            obj_[i].second.dumpTo(os, indent, depth + 1);
        }
        if (indent >= 0) {
            os << '\n';
            for (int d = 0; d < indent * depth; ++d) os << ' ';
        }
        os << '}';
        return;
    }
}

inline std::string JSONValue::dump(int indent) const {
    std::ostringstream oss;
    dumpTo(oss, indent, 0);
    return oss.str();
}

// ============================================================================
// Parsing
// ============================================================================

class JSONParser {
public:
    JSONParser(const char* data, std::size_t size)
        : data_(data), size_(size), pos_(0) {}

    bool parse(JSONValue& out, std::string* error) {
        skipWhitespace();
        if (!parseValue(out, error)) return false;
        skipWhitespace();
        if (pos_ != size_) {
            if (error) *error = "Trailing data at position " + std::to_string(pos_);
            return false;
        }
        return true;
    }

private:
    const char* data_;
    std::size_t size_;
    std::size_t pos_;

    bool atEnd() const { return pos_ >= size_; }
    char peek() const { return data_[pos_]; }
    char advance() { return data_[pos_++]; }

    void skipWhitespace() {
        while (pos_ < size_) {
            char c = data_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
                ++pos_;
            else
                break;
        }
    }

    bool match(char c) {
        if (!atEnd() && data_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parseValue(JSONValue& out, std::string* error) {
        if (atEnd()) {
            if (error) *error = "Unexpected end of input";
            return false;
        }
        char c = peek();
        if (c == '{') return parseObject(out, error);
        if (c == '[') return parseArray(out, error);
        if (c == '"') {
            std::string s;
            if (!parseString(s, error)) return false;
            out = JSONValue(s);
            return true;
        }
        if (c == 't') return parseLiteral("true", true, out, error);
        if (c == 'f') return parseLiteral("false", false, out, error);
        if (c == 'n') return parseLiteral("null", false, out, error, true);
        if (c == '-' || (c >= '0' && c <= '9'))
            return parseNumber(out, error);

        if (error) *error = "Unexpected character '" + std::string(1, c) +
                            "' at position " + std::to_string(pos_);
        return false;
    }

    bool parseLiteral(const char* lit, bool val, JSONValue& out,
                      std::string* error, bool isNull = false) {
        std::size_t len = std::strlen(lit);
        if (pos_ + len > size_ || std::strncmp(data_ + pos_, lit, len) != 0) {
            if (error) *error = "Expected '" + std::string(lit) + "'";
            return false;
        }
        pos_ += len;
        if (isNull) out = JSONValue();
        else out = JSONValue(val);
        return true;
    }

    bool parseString(std::string& out, std::string* error) {
        if (!match('"')) {
            if (error) *error = "Expected '\"'";
            return false;
        }
        out.clear();
        while (!atEnd()) {
            char c = advance();
            if (c == '"') return true;
            if (c == '\\') {
                if (atEnd()) {
                    if (error) *error = "Unexpected end in escape sequence";
                    return false;
                }
                char e = advance();
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        if (pos_ + 4 > size_) {
                            if (error) *error = "Invalid \\u escape";
                            return false;
                        }
                        auto hexVal = [](char c) -> int {
                            if (c >= '0' && c <= '9') return c - '0';
                            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                            return 0;
                        };
                        int code = (hexVal(data_[pos_]) << 12) |
                                   (hexVal(data_[pos_ + 1]) << 8) |
                                   (hexVal(data_[pos_ + 2]) << 4) |
                                   hexVal(data_[pos_ + 3]);
                        pos_ += 4;
                        // Encode as UTF-8.
                        if (code < 0x80) {
                            out += static_cast<char>(code);
                        } else if (code < 0x800) {
                            out += static_cast<char>(0xC0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3F));
                        } else {
                            out += static_cast<char>(0xE0 | (code >> 12));
                            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                            out += static_cast<char>(0x80 | (code & 0x3F));
                        }
                        break;
                    }
                    default:
                        if (error) *error = "Invalid escape character";
                        return false;
                }
            } else {
                out += c;
            }
        }
        if (error) *error = "Unterminated string";
        return false;
    }

    bool parseNumber(JSONValue& out, std::string* error) {
        std::size_t start = pos_;
        if (peek() == '-') advance();
        if (atEnd()) {
            if (error) *error = "Invalid number";
            return false;
        }
        if (peek() == '0') {
            advance();
        } else if (peek() >= '1' && peek() <= '9') {
            while (!atEnd() && peek() >= '0' && peek() <= '9') advance();
        } else {
            if (error) *error = "Invalid number";
            return false;
        }

        bool isFloat = false;
        if (match('.')) {
            isFloat = true;
            if (atEnd()) {
                if (error) *error = "Invalid number (no digits after decimal)";
                return false;
            }
            while (!atEnd() && peek() >= '0' && peek() <= '9') advance();
        }
        if (match('e') || match('E')) {
            isFloat = true;
            match('+') || match('-');
            if (atEnd() || peek() < '0' || peek() > '9') {
                if (error) *error = "Invalid exponent";
                return false;
            }
            while (!atEnd() && peek() >= '0' && peek() <= '9') advance();
        }

        // Non-throwing conversion (the Wasm build has no exceptions, so
        // std::stod / std::stoll on "1e999" or a 30-digit integer aborted).
        // Integers outside int64 fall back to double like other JSON
        // parsers; a value outside double's range is a parse error.
        std::string_view numStr(data_ + start, pos_ - start);
        if (!isFloat) {
            long long iv = 0;
            if (fm::parseInt64(numStr, iv) == fm::NumberParseResult::Ok) {
                out = JSONValue(iv);
                return true;
            }
        }
        double dv = 0.0;
        if (fm::parseDouble(numStr, dv) != fm::NumberParseResult::Ok) {
            if (error) *error = "Number out of range: " + fm::numberExcerpt(numStr);
            return false;
        }
        out = JSONValue(dv);
        return true;
    }

    bool parseArray(JSONValue& out, std::string* error) {
        if (!match('[')) {
            if (error) *error = "Expected '['";
            return false;
        }
        std::vector<JSONValue> arr;
        skipWhitespace();
        if (match(']')) {
            out = JSONValue(std::move(arr));
            return true;
        }
        while (true) {
            JSONValue v;
            if (!parseValue(v, error)) return false;
            arr.push_back(std::move(v));
            skipWhitespace();
            if (match(',')) {
                skipWhitespace();
                continue;
            }
            if (match(']')) break;
            if (error) *error = "Expected ',' or ']'";
            return false;
        }
        out = JSONValue(std::move(arr));
        return true;
    }

    bool parseObject(JSONValue& out, std::string* error) {
        if (!match('{')) {
            if (error) *error = "Expected '{'";
            return false;
        }
        JSONObject obj;
        skipWhitespace();
        if (match('}')) {
            out = JSONValue(std::move(obj));
            return true;
        }
        while (true) {
            skipWhitespace();
            std::string key;
            if (!parseString(key, error)) return false;
            skipWhitespace();
            if (!match(':')) {
                if (error) *error = "Expected ':'";
                return false;
            }
            skipWhitespace();
            JSONValue val;
            if (!parseValue(val, error)) return false;
            // Remove existing key.
            for (auto it = obj.begin(); it != obj.end(); ++it) {
                if (it->first == key) {
                    it->second = std::move(val);
                    goto next_pair;
                }
            }
            obj.emplace_back(std::move(key), std::move(val));
        next_pair:
            skipWhitespace();
            if (match(',')) {
                skipWhitespace();
                continue;
            }
            if (match('}')) break;
            if (error) *error = "Expected ',' or '}'";
            return false;
        }
        out = JSONValue(std::move(obj));
        return true;
    }
};

inline bool JSONValue::parse(const std::string& text, JSONValue& out,
                             std::string* error) {
    JSONParser parser(text.data(), text.size());
    return parser.parse(out, error);
}

inline bool JSONValue::parse(const char* text, std::size_t len,
                             JSONValue& out, std::string* error) {
    JSONParser parser(text, len);
    return parser.parse(out, error);
}

} // namespace fm
