// ============================================================================
// FM Engine — Core: Config / Settings System (Step 27g)
// ----------------------------------------------------------------------------
// A typed configuration system for engine settings. Supports loading,
// saving, merging, and querying configuration values of common types
// (bool, int, float, string) with a string-keyed map.
//
//   ConfigValue   — a type-erased config value (bool/int/float/string).
//   ConfigManager — manages named config values, load/save from JSON,
//                   merge, typed accessors, and default values.
//
// No engine systems are modified — this is a new core-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <variant>
#include <vector>

#include "shared/Json.h"

namespace fm {

// ============================================================================
// ConfigValue — a type-erased configuration value
// ============================================================================

// A configuration value that can hold a bool, int, float, or string.
// Uses std::variant for type-safe storage.
using ConfigValue = std::variant<bool, int, float, std::string>;

// ============================================================================
// ConfigManager — typed configuration management
// ============================================================================

// Manages a set of configuration key-value pairs.
// Supports typed get/set, default values, load/save to JSON, and
// merging configurations. Thread-safe for concurrent access.
class ConfigManager {
public:
    ConfigManager() = default;

    // ---- Set ----

    // Sets a configuration value by key.
    void set(const std::string& key, const ConfigValue& value) {
        std::lock_guard<std::mutex> lock(mutex_);
        values_[key] = value;
    }

    void setBool(const std::string& key, bool value) { set(key, value); }
    void setInt(const std::string& key, int value) { set(key, value); }
    void setFloat(const std::string& key, float value) { set(key, value); }
    void setString(const std::string& key, const std::string& value) {
        set(key, value);
    }

    // ---- Get ----

    // Returns a pointer to the value for the given key, or nullptr.
    const ConfigValue* get(const std::string& key) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = values_.find(key);
        return it != values_.end() ? &it->second : nullptr;
    }

    // Returns the value for the given key, or the default if not found
    // or type mismatch.
    template <typename T>
    T getOr(const std::string& key, const T& defaultValue) const {
        const ConfigValue* v = get(key);
        if (v) {
            if (const T* typed = std::get_if<T>(v)) {
                return *typed;
            }
        }
        return defaultValue;
    }

    // Type-checked getter. Returns true and sets the output if the
    // value exists and is of the correct type.
    bool getBool(const std::string& key, bool& out) const {
        const ConfigValue* v = get(key);
        if (v) { if (const bool* b = std::get_if<bool>(v)) { out = *b; return true; } }
        return false;
    }
    bool getInt(const std::string& key, int& out) const {
        const ConfigValue* v = get(key);
        if (v) { if (const int* i = std::get_if<int>(v)) { out = *i; return true; } }
        return false;
    }
    bool getFloat(const std::string& key, float& out) const {
        const ConfigValue* v = get(key);
        if (v) { if (const float* f = std::get_if<float>(v)) { out = *f; return true; } }
        return false;
    }
    bool getString(const std::string& key, std::string& out) const {
        const ConfigValue* v = get(key);
        if (v) { if (const std::string* s = std::get_if<std::string>(v)) { out = *s; return true; } }
        return false;
    }

    // ---- Removal ----

    bool remove(const std::string& key) {
        std::lock_guard<std::mutex> lock(mutex_);
        return values_.erase(key) > 0;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        values_.clear();
    }

    // ---- Query ----

    bool has(const std::string& key) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return values_.find(key) != values_.end();
    }

    std::size_t count() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return values_.size();
    }

    std::vector<std::string> keys() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> result;
        result.reserve(values_.size());
        for (const auto& [k, _] : values_) result.push_back(k);
        return result;
    }

    // ---- Merge ----

    // Merges another ConfigManager's values into this one. Values from
    // the other manager overwrite existing keys.
    void merge(const ConfigManager& other) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& [key, val] : other.values_) {
            values_[key] = val;
        }
    }

    // ---- JSON load/save ----

    std::string saveToJson() const {
        std::vector<std::pair<std::string, JsonValue>> pairs;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& [key, val] : values_) {
                JsonValue v;
                if (std::holds_alternative<bool>(val)) {
                    v = JsonValue::makeBool(std::get<bool>(val));
                } else if (std::holds_alternative<int>(val)) {
                    v = JsonValue::makeNumber(static_cast<double>(std::get<int>(val)));
                } else if (std::holds_alternative<float>(val)) {
                    v = JsonValue::makeNumber(static_cast<double>(std::get<float>(val)));
                } else {
                    v = JsonValue::makeString(std::get<std::string>(val));
                }
                pairs.emplace_back(key, v);
            }
        }
        JsonValue root = JsonValue::makeObject(std::move(pairs));
        return serializeJson(root);
    }

    bool loadFromJson(const std::string& jsonText) {
        JsonValue root;
        if (!parseJson(jsonText, root)) return false;
        if (root.type() != JsonValue::Type::Object) return false;

        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& pair : root.asObject()) {
            const std::string& key = pair.first;
            const JsonValue& v = pair.second;
            if (v.type() == JsonValue::Type::Bool) {
                values_[key] = v.asBool();
            } else if (v.type() == JsonValue::Type::Number) {
                double d = v.asNumber();
                // Preserve float vs int: use int if whole, float otherwise.
                if (d == static_cast<double>(static_cast<int>(d))) {
                    values_[key] = static_cast<int>(d);
                } else {
                    values_[key] = static_cast<float>(d);
                }
            } else if (v.type() == JsonValue::Type::String) {
                values_[key] = v.asString();
            }
        }
        return true;
    }

private:
    std::map<std::string, ConfigValue> values_;
    mutable std::mutex mutex_;
};

} // namespace fm
