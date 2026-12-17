#pragma once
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
                default: oss << c; break;
            }
        }
        oss << '"';
    };

    auto writeNumber = [&](double v) {
        // Write the number to a temporary stream so we can strip trailing
        // zeros from the number alone, not from the accumulated output.
        std::ostringstream numStream;
        numStream << std::setprecision(6) << v;
        std::string s = numStream.str();
        // Strip trailing zeros / trailing dot for cleaner output.
        if (s.find('.') != std::string::npos) {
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
