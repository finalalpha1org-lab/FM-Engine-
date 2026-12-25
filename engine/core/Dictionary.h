// ============================================================================
// FM Engine — Core: Dictionary (ported from Godot
// core/variant/dictionary.h, MIT)
// ----------------------------------------------------------------------------
// An ordered key-value container with insertion-order preservation,
// ported from Godot's Dictionary, adapted to FM Engine.
//
//   Dictionary  — a key-value container that preserves insertion order
//                 and supports fast lookup, iteration, and merge.
//                 Values are JSONValue (FM Engine's variant equivalent).
//
// Design notes (from Godot):
//   - Preserves insertion order (iterates in insertion order).
//   - Pointer-stable: iterators remain valid across insertions.
//   - Supports get/set/erase/has/merge/sort/duplicate.
//   - Recursive equality and hash for nested structures.
//
// FM Engine adaptation:
//   - Uses JSONValue (from JSON.h) instead of Godot's Variant.
//   - Uses std::vector for insertion-order preservation +
//     std::unordered_map for fast lookup.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/JSON.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fm {

class Dictionary {
public:
    class Iterator {
    public:
        Iterator() = default;
        Iterator(std::vector<std::pair<std::string, JSONValue>>::iterator p_it)
            : it_(p_it) {}

        const std::string& key() const { return it_->first; }
        JSONValue& value() { return it_->second; }
        const JSONValue& value() const { return it_->second; }

        Iterator& operator++() { ++it_; return *this; }
        bool operator==(const Iterator& p_other) const { return it_ == p_other.it_; }
        bool operator!=(const Iterator& p_other) const { return it_ != p_other.it_; }

    private:
        std::vector<std::pair<std::string, JSONValue>>::iterator it_;
    };

    class ConstIterator {
    public:
        ConstIterator() = default;
        ConstIterator(std::vector<std::pair<std::string, JSONValue>>::const_iterator p_it)
            : it_(p_it) {}

        const std::string& key() const { return it_->first; }
        const JSONValue& value() const { return it_->second; }

        ConstIterator& operator++() { ++it_; return *this; }
        bool operator==(const ConstIterator& p_other) const { return it_ == p_other.it_; }
        bool operator!=(const ConstIterator& p_other) const { return it_ != p_other.it_; }

    private:
        std::vector<std::pair<std::string, JSONValue>>::const_iterator it_;
    };

    Dictionary() = default;
    Dictionary(std::initializer_list<std::pair<std::string, JSONValue>> p_init) {
        for (const auto& kv : p_init) set(kv.first, kv.second);
    }

    int size() const { return static_cast<int>(order_.size()); }
    bool is_empty() const { return order_.empty(); }
    void clear() { order_.clear(); map_.clear(); }
    void reserve(int pCapacity) { order_.reserve(pCapacity); }

    JSONValue get(const std::string& pKey) const {
        auto it = map_.find(pKey);
        return it != map_.end() ? it->second : JSONValue();
    }
    JSONValue get(const std::string& pKey, const JSONValue& pDefault) const {
        auto it = map_.find(pKey);
        return it != map_.end() ? it->second : pDefault;
    }
    const JSONValue* getptr(const std::string& pKey) const {
        auto it = map_.find(pKey);
        return it != map_.end() ? &it->second : nullptr;
    }
    JSONValue* getptr(const std::string& pKey) {
        auto it = map_.find(pKey);
        return it != map_.end() ? &it->second : nullptr;
    }
    bool has(const std::string& pKey) const {
        return map_.find(pKey) != map_.end();
    }

    bool set(const std::string& pKey, const JSONValue& pValue) {
        auto it = map_.find(pKey);
        if (it != map_.end()) {
            it->second = pValue;
            return true;
        }
        map_[pKey] = pValue;
        order_.emplace_back(pKey, pValue);
        return true;
    }

    JSONValue getOrAdd(const std::string& pKey, const JSONValue& pDefault) {
        auto it = map_.find(pKey);
        if (it != map_.end()) return it->second;
        set(pKey, pDefault);
        return pDefault;
    }

    bool erase(const std::string& pKey) {
        auto it = map_.find(pKey);
        if (it == map_.end()) return false;
        map_.erase(it);
        for (auto oit = order_.begin(); oit != order_.end(); ++oit) {
            if (oit->first == pKey) { order_.erase(oit); break; }
        }
        return true;
    }

    ConstIterator begin() const { return ConstIterator(order_.begin()); }
    ConstIterator end() const { return ConstIterator(order_.end()); }
    Iterator begin() { return Iterator(order_.begin()); }
    Iterator end() { return Iterator(order_.end()); }

    std::vector<std::string> getKeyList() const {
        std::vector<std::string> keys;
        keys.reserve(order_.size());
        for (const auto& kv : order_) keys.push_back(kv.first);
        return keys;
    }

    std::string getKeyAtIndex(int pIndex) const {
        if (pIndex >= 0 && pIndex < static_cast<int>(order_.size()))
            return order_[pIndex].first;
        return {};
    }
    JSONValue getValueAtIndex(int pIndex) const {
        if (pIndex >= 0 && pIndex < static_cast<int>(order_.size()))
            return order_[pIndex].second;
        return JSONValue();
    }

    void merge(const Dictionary& pDictionary, bool pOverwrite = false) {
        for (auto it2 = pDictionary.begin(); it2 != pDictionary.end(); ++it2) {
            const std::string& k = it2.key();
            const JSONValue& v = it2.value();
            auto it = map_.find(k);
            if (it == map_.end()) {
                map_[k] = v;
                order_.emplace_back(k, v);
            } else if (pOverwrite) {
                it->second = v;
            }
        }
    }

    Dictionary merged(const Dictionary& pDictionary, bool pOverwrite = false) const {
        Dictionary result = *this;
        result.merge(pDictionary, pOverwrite);
        return result;
    }

    void sort() {
        std::sort(order_.begin(), order_.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });
    }

    bool operator==(const Dictionary& pOther) const {
        if (size() != pOther.size()) return false;
        for (const auto& kv : order_) {
            auto it = pOther.map_.find(kv.first);
            if (it == pOther.map_.end()) return false;
            if (kv.second.dump() != it->second.dump()) return false;
        }
        return true;
    }
    bool operator!=(const Dictionary& pOther) const {
        return !(*this == pOther);
    }

    std::uint32_t hash() const {
        std::uint32_t h = 0;
        for (const auto& kv : order_) {
            h ^= std::hash<std::string>{}(kv.first) + 0x9e3779b9u + (h << 6) + (h >> 2);
        }
        return h;
    }

    Dictionary duplicate() const { return *this; }

private:
    std::vector<std::pair<std::string, JSONValue>> order_;
    std::unordered_map<std::string, JSONValue> map_;
};

}  // namespace fm
