#pragma once
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// FM Engine shared — minimal, self-contained JSON support.
//
// A small JSON value type with a recursive-descent parser and a
// serializer. Supports the standard JSON subset: null, true/false,
// numbers, strings, arrays and objects. No external dependencies.

namespace fm {

class JsonValue {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    JsonValue() = default;

    static JsonValue makeNull() { return JsonValue(); }
    static JsonValue makeBool(bool value) { return JsonValue(value); }
    static JsonValue makeNumber(double value) { return JsonValue(value); }
    static JsonValue makeString(std::string value) {
        return JsonValue(std::move(value));
    }
    static JsonValue makeArray(std::vector<JsonValue> values) {
        return JsonValue(std::move(values));
    }
    static JsonValue makeObject(std::vector<std::pair<std::string, JsonValue>> pairs) {
        return JsonValue(std::move(pairs));
    }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool asBool() const { return bool_; }
    double asNumber() const { return number_; }
    const std::string& asString() const { return string_; }
    const std::vector<JsonValue>& asArray() const { return array_; }
    const std::vector<std::pair<std::string, JsonValue>>& asObject() const {
        return object_;
    }

    // Finds an object member by key; nullptr if absent.
    const JsonValue* find(const std::string& key) const {
        for (const auto& pair : object_) {
            if (pair.first == key) return &pair.second;
        }
        return nullptr;
    }

private:
    explicit JsonValue(bool value) : type_(Type::Bool), bool_(value) {}
    explicit JsonValue(double value) : type_(Type::Number), number_(value) {}
    explicit JsonValue(std::string value) : type_(Type::String), string_(std::move(value)) {}
    explicit JsonValue(std::vector<JsonValue> values)
        : type_(Type::Array), array_(std::move(values)) {}
    explicit JsonValue(std::vector<std::pair<std::string, JsonValue>> pairs)
        : type_(Type::Object), object_(std::move(pairs)) {}

    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<JsonValue> array_;
    std::vector<std::pair<std::string, JsonValue>> object_;
};

// Parses a JSON document. Returns false on malformed input.
inline bool parseJson(const std::string& text, JsonValue& out) {
    std::size_t pos = 0;

    auto skipWhitespace = [&]() {
        while (pos < text.size() &&
               (text[pos] == ' ' || text[pos] == '\t' ||
                text[pos] == '\n' || text[pos] == '\r')) {
            ++pos;
        }
    };

    // Parses a JSON string (with basic escapes) starting at the opening
    // quote. Returns false on malformed input.
    auto parseString = [&](std::string& out) -> bool {
        if (pos >= text.size() || text[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < text.size()) {
            char c = text[pos];
            if (c == '"') {
                ++pos;
                return true;
            }
            if (c == '\\') {
                ++pos;
                if (pos >= text.size()) return false;
                char esc = text[pos++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 't': out.push_back('\t'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'r': out.push_back('\r'); break;
                    case 'u': {
                        // \uXXXX (with UTF-16 surrogate pairs) -> UTF-8.
                        auto hex4 = [&](unsigned& cp) -> bool {
                            if (pos + 4 > text.size()) return false;
                            cp = 0;
                            for (int k = 0; k < 4; ++k) {
                                char h = text[pos++];
                                cp <<= 4;
                                if (h >= '0' && h <= '9') cp |= unsigned(h - '0');
                                else if (h >= 'a' && h <= 'f') cp |= unsigned(h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') cp |= unsigned(h - 'A' + 10);
                                else return false;
                            }
                            return true;
                        };
                        unsigned cp = 0;
                        if (!hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            unsigned lo = 0;
                            if (pos + 6 > text.size() || text[pos] != '\\' || text[pos + 1] != 'u') return false;
                            pos += 2;
                            if (!hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            return false;  // lone low surrogate
                        }
                        if (cp < 0x80) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else if (cp < 0x10000) {
                            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default: return false;
                }
                continue;
            }
            out.push_back(c);
            ++pos;
        }
        return false;
    };

    // Parses a value starting at pos into `out`; returns false on failure.
    std::function<bool(JsonValue&)> parseValue;
    parseValue = [&](JsonValue& out) -> bool {
        skipWhitespace();
        if (pos >= text.size()) return false;
        char c = text[pos];
        if (c == '{') {
            ++pos;
            std::vector<std::pair<std::string, JsonValue>> object;
            skipWhitespace();
            if (pos < text.size() && text[pos] == '}') {
                ++pos;
                out = JsonValue::makeObject(std::move(object));
                return true;
            }
            while (true) {
                skipWhitespace();
                if (pos >= text.size() || text[pos] != '"') return false;
                std::string key;
                if (!parseString(key)) return false;
                skipWhitespace();
                if (pos >= text.size() || text[pos] != ':') return false;
                ++pos;
                JsonValue value;
                if (!parseValue(value)) return false;
                object.emplace_back(std::move(key), std::move(value));
                skipWhitespace();
                if (pos >= text.size()) return false;
                if (text[pos] == ',') {
                    ++pos;
                    continue;
                }
                if (text[pos] == '}') {
                    ++pos;
                    out = JsonValue::makeObject(std::move(object));
                    return true;
                }
                return false;
            }
        }
        if (c == '[') {
            ++pos;
            std::vector<JsonValue> array;
            skipWhitespace();
            if (pos < text.size() && text[pos] == ']') {
                ++pos;
                out = JsonValue::makeArray(std::move(array));
                return true;
            }
            while (true) {
                JsonValue value;
                if (!parseValue(value)) return false;
                array.push_back(std::move(value));
                skipWhitespace();
                if (pos >= text.size()) return false;
                if (text[pos] == ',') {
                    ++pos;
                    continue;
                }
                if (text[pos] == ']') {
                    ++pos;
                    out = JsonValue::makeArray(std::move(array));
                    return true;
                }
                return false;
            }
        }
        if (c == '"') {
            std::string str;
            if (!parseString(str)) return false;
            out = JsonValue::makeString(std::move(str));
            return true;
        }
        if (c == 't') {
            if (text.compare(pos, 4, "true") != 0) return false;
            pos += 4;
            out = JsonValue::makeBool(true);
            return true;
        }
        if (c == 'f') {
            if (text.compare(pos, 5, "false") != 0) return false;
            pos += 5;
            out = JsonValue::makeBool(false);
            return true;
        }
        if (c == 'n') {
            if (text.compare(pos, 4, "null") != 0) return false;
            pos += 4;
            out = JsonValue::makeNull();
            return true;
        }
        // Number.
        std::size_t start = pos;
        if (pos < text.size() && (text[pos] == '-' || text[pos] == '+')) ++pos;
        while (pos < text.size() &&
               (std::isdigit(static_cast<unsigned char>(text[pos])) ||
                text[pos] == '.' || text[pos] == 'e' || text[pos] == 'E' ||
                text[pos] == '-' || text[pos] == '+')) {
            ++pos;
        }
        if (start == pos) return false;
        out = JsonValue::makeNumber(std::strtod(text.substr(start, pos - start).c_str(), nullptr));
        return true;
    };


    if (!parseValue(out)) return false;
    skipWhitespace();
    return pos == text.size(); // trailing content is not allowed
}

// Serializes a JSON value to a compact string.
inline std::string serializeJson(const JsonValue& value) {
    std::ostringstream oss;

    auto writeString = [&](const std::string& s) {
        oss << '"';
        for (char c : s) {
            switch (c) {
                case '"': oss << "\\\""; break;
                case '\\': oss << "\\\\"; break;
                case '\n': oss << "\\n"; break;
                case '\t': oss << "\\t"; break;
                case '\r': oss << "\\r"; break;
                case '\b': oss << "\\b"; break;
                case '\f': oss << "\\f"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20) {
                        // Other control characters must be \u-escaped.
                        static const char* hex = "0123456789abcdef";
                        oss << "\\u00" << hex[(c >> 4) & 0xF] << hex[c & 0xF];
                    } else {
                        oss << c;
                    }
                    break;
            }
        }
        oss << '"';
    };

    auto writeNumber = [&](double v) {
        // Write the number to a temporary stream so we can strip trailing
        // zeros from the number alone, not from the accumulated output.
        if (!std::isfinite(v)) { oss << "null"; return; }  // JSON has no NaN/Inf
        // Integers (ids, sizes, hashes, counts) are always written exactly:
        // the float-aware shortening below would turn 4294967296 into
        // "4.2949673e+09" (= 4294967300 when read back).
        if (v == std::trunc(v) && std::fabs(v) < 9007199254740992.0) {
            oss << static_cast<long long>(v);
            return;
        }
        // Fractions: shortest precision (starting at the historical 6
        // digits) that round-trips exactly as a double, or — for values that
        // are exactly floats (most engine data) — to the same float, so 0.1f
        // stays "0.1". Such a value may read back as a slightly different
        // double (1234567.25 -> "1234567.2") but always as the same float.
        const bool isFloat = v != std::trunc(v) && static_cast<double>(static_cast<float>(v)) == v;
        std::string s;
        for (int prec = 6; prec <= 17; ++prec) {
            std::ostringstream numStream;
            numStream << std::setprecision(prec) << v;
            s = numStream.str();
            double back = std::strtod(s.c_str(), nullptr);
            if (back == v || (isFloat && static_cast<float>(back) == static_cast<float>(v))) break;
        }
        // Strip trailing zeros / trailing dot (never inside an exponent:
        // "1.2e+10" must not become "1.2e+1").
        if (s.find('.') != std::string::npos && s.find_first_of("eE") == std::string::npos) {
            while (!s.empty() && s.back() == '0') s.pop_back();
            if (!s.empty() && s.back() == '.') s.pop_back();
        }
        oss << s;
    };

    std::function<void(const JsonValue&)> writeValue;
    writeValue = [&](const JsonValue& v) {
        switch (v.type()) {
            case JsonValue::Type::Null: oss << "null"; break;
            case JsonValue::Type::Bool: oss << (v.asBool() ? "true" : "false"); break;
            case JsonValue::Type::Number: writeNumber(v.asNumber()); break;
            case JsonValue::Type::String: writeString(v.asString()); break;
            case JsonValue::Type::Array: {
                oss << '[';
                bool first = true;
                for (const auto& item : v.asArray()) {
                    if (!first) oss << ',';
                    first = false;
                    writeValue(item);
                }
                oss << ']';
                break;
            }
            case JsonValue::Type::Object: {
                oss << '{';
                bool first = true;
                for (const auto& pair : v.asObject()) {
                    if (!first) oss << ',';
                    first = false;
                    writeString(pair.first);
                    oss << ':';
                    writeValue(pair.second);
                }
                oss << '}';
                break;
            }
        }
    };

    writeValue(value);
    return oss.str();
}

} // namespace fm
