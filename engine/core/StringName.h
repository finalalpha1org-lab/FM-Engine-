// ============================================================================
// FM Engine — Core: StringName (ported from Godot core/string/string_name.h, MIT)
// ----------------------------------------------------------------------------
// An interned string with copy-on-write / reference-counted semantics,
// ported from Godot's StringName, adapted to FM Engine.
//
//   StringName  — a string that is interned: two StringNames with the
//                 same content share the same underlying buffer, making
//                 equality checks O(1) (pointer comparison) and lookups
//                 fast. This is critical for hot paths like signal
//                 emission, method dispatch, and property access.
//
// Design notes (from Godot):
//   - Interning: all StringNames with the same content share one buffer.
//   - Equality is pointer comparison (_data == p_name._data).
//   - Hash is cached in the interned data.
//   - Copy-on-write via SafeRefCount (shared buffer, refcounted).
//   - SNAME macro for cached StringName creation in hot paths.
//
// FM Engine adaptation:
//   - Uses std::shared_ptr for the interned data (simplified CoW).
//   - Comparison via pointer identity (same as Godot).
//   - Uses std::string for the underlying content.
//   - Thread-safe interning via a global mutex-protected registry.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace fm {

class StringName {
public:
    // Interned data: holds the string content and a cached hash.
    struct Data {
        std::string name;
        std::uint32_t hash = 0;
    };

    StringName() = default;

    // Construct from a C string (interns the content).
    StringName(const char* pName) { setFromString(pName ? std::string(pName) : std::string()); }

    // Construct from a std::string (interns the content).
    StringName(const std::string& pName) { setFromString(pName); }

    // Copy
    StringName(const StringName& pOther) : data_(pOther.data_) {}

    // Move
    StringName(StringName&& pOther) noexcept : data_(std::move(pOther.data_)) {
        pOther.data_.reset();
    }

    // Assignment
    StringName& operator=(const StringName& pOther) {
        data_ = pOther.data_;
        return *this;
    }
    StringName& operator=(StringName&& pOther) noexcept {
        data_ = std::move(pOther.data_);
        pOther.data_.reset();
        return *this;
    }

    ~StringName() = default;

    // ---- Comparison ----
    // O(1) pointer comparison (same interned data = equal content).
    bool operator==(const StringName& pOther) const {
        return data_.get() == pOther.data_.get();
    }
    bool operator!=(const StringName& pOther) const {
        return data_.get() != pOther.data_.get();
    }
    bool operator<(const StringName& pOther) const {
        if (data_.get() == pOther.data_.get()) return false;
        if (!data_) return true;
        if (!pOther.data_) return false;
        return data_->name < pOther.data_->name;
    }

    // Compare against raw strings.
    bool operator==(const char* pName) const {
        if (!data_) return pName == nullptr || pName[0] == '\0';
        return data_->name == pName;
    }
    bool operator!=(const char* pName) const {
        return !(*this == pName);
    }
    bool operator==(const std::string& pName) const {
        if (!data_) return pName.empty();
        return data_->name == pName;
    }
    bool operator!=(const std::string& pName) const {
        return !(*this == pName);
    }

    // ---- Access ----
    const std::string& string() const {
        static const std::string empty;
        return data_ ? data_->name : empty;
    }

    const char* c_str() const {
        return data_ ? data_->name.c_str() : "";
    }

    std::size_t length() const {
        return data_ ? data_->name.size() : 0;
    }

    bool is_empty() const { return !data_; }

    std::uint32_t hash() const {
        if (data_) return data_->hash;
        return 0;
    }

private:
    void setFromCString(const char* pName) {
        data_ = intern(pName ? std::string(pName) : std::string());
    }
    void setFromString(const std::string& pName) {
        data_ = intern(pName);
    }

    // Interns the content: returns a shared_ptr to the interned Data.
    static std::shared_ptr<Data> intern(const std::string& pName) {
        static std::mutex interningMutex;
        static std::unordered_map<std::string, std::shared_ptr<Data>> registry;

        std::lock_guard<std::mutex> lock(interningMutex);
        auto it = registry.find(pName);
        if (it != registry.end()) {
            return it->second;
        }
        auto data = std::make_shared<Data>();
        data->name = pName;
        data->hash = hashString(pName);
        registry[pName] = data;
        return data;
    }

    static std::uint32_t hashString(const std::string& pStr) {
        std::uint32_t h = 2166136261u;
        for (char c : pStr) {
            h ^= static_cast<std::uint32_t>(static_cast<unsigned char>(c));
            h *= 16777619u;
        }
        return h;
    }

    std::shared_ptr<Data> data_;
};

// SNAME macro: creates a cached StringName for hot paths.
#define FM_SNAME(m_arg) \
    ([]() -> const fm::StringName& { \
        static fm::StringName sname = fm::StringName(m_arg); \
        return sname; \
    })()

}  // namespace fm
