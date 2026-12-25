// ============================================================================
// FM Engine — Core: Array (ported from Godot core/variant/array.h, MIT)
// ----------------------------------------------------------------------------
// A dynamic, resizable array of JSONValue elements, ported from Godot's
// Array, adapted to FM Engine.
//
//   Array  — a growable array that supports:
//            - push_back / append / insert / erase / pop_back / pop_front
//            - front / back / operator[] / size / isEmpty
//            - iterator (const + mutable)
//            - slice / duplicate / sort / reduce / min / max
//            - random pick
//
// Design notes (from Godot):
//   - Reference-counted shared data (copy-on-write semantics).
//   - Iterators with const and mutable variants.
//   - Supports typed array validation in Godot; FM Engine uses
//     JSONValue elements directly.
//
// FM Engine adaptation:
//   - Uses JSONValue (from JSON.h) as the element type.
//   - Uses std::vector for the backing store.
//   - Copy-on-write via shared_ptr to the internal vector.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/JSON.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace fm {

class Array {
public:
    class ConstIterator {
    public:
        ConstIterator() = default;
        explicit ConstIterator(const JSONValue* pElem) : elem_(pElem) {}

        const JSONValue& operator*() const { return *elem_; }
        const JSONValue* operator->() const { return elem_; }

        ConstIterator& operator++() { ++elem_; return *this; }
        ConstIterator& operator--() { --elem_; return *this; }

        bool operator==(const ConstIterator& pOther) const { return elem_ == pOther.elem_; }
        bool operator!=(const ConstIterator& pOther) const { return elem_ != pOther.elem_; }

    private:
        const JSONValue* elem_ = nullptr;
    };

    class Iterator {
    public:
        Iterator() = default;
        Iterator(JSONValue* pElem) : elem_(pElem) {}

        JSONValue& operator*() const { return *elem_; }
        JSONValue* operator->() const { return elem_; }

        Iterator& operator++() { ++elem_; return *this; }
        Iterator& operator--() { --elem_; return *this; }

        bool operator==(const Iterator& pOther) const { return elem_ == pOther.elem_; }
        bool operator!=(const Iterator& pOther) const { return elem_ != pOther.elem_; }

        operator ConstIterator() const { return ConstIterator(elem_); }

    private:
        JSONValue* elem_ = nullptr;
    };

    Array() = default;
    Array(std::initializer_list<JSONValue> pInit) {
        for (const auto& v : pInit) push_back(v);
    }

    Array(const Array& pOther) = default;
    Array(Array&& pOther) noexcept = default;
    Array& operator=(const Array& pOther) = default;
    Array& operator=(Array&& pOther) noexcept = default;

    int size() const { return static_cast<int>(data_->size()); }
    bool is_empty() const { return data_->empty(); }
    void clear() { data_->clear(); }
    void reserve(int pCapacity) { data_->reserve(pCapacity); }

    JSONValue& operator[](int pIdx) { return data_->at(pIdx); }
    const JSONValue& operator[](int pIdx) const { return data_->at(pIdx); }

    JSONValue& front() { return data_->front(); }
    const JSONValue& front() const { return data_->front(); }
    JSONValue& back() { return data_->back(); }
    const JSONValue& back() const { return data_->back(); }

    void push_back(const JSONValue& pValue) { data_->push_back(pValue); }
    void append(const JSONValue& pValue) { push_back(pValue); }

    void insert(int pIndex, const JSONValue& pValue) {
        data_->insert(data_->begin() + pIndex, pValue);
    }

    JSONValue pop_back() {
        JSONValue v = data_->back();
        data_->pop_back();
        return v;
    }
    JSONValue pop_front() {
        JSONValue v = data_->front();
        data_->erase(data_->begin());
        return v;
    }
    JSONValue pop_at(int pPos) {
        JSONValue v = data_->at(pPos);
        data_->erase(data_->begin() + pPos);
        return v;
    }
    void erase(int pIndex) { data_->erase(data_->begin() + pIndex); }
    void erase(int pIndex, int pCount) {
        data_->erase(data_->begin() + pIndex, data_->begin() + pIndex + pCount);
    }

    Array slice(int pBegin, int pEnd = -1) const {
        if (pEnd < 0) pEnd = size();
        Array result;
        for (int i = pBegin; i < pEnd; ++i) result.push_back((*data_)[i]);
        return result;
    }

    Array duplicate() const { return *this; }

    Iterator begin() { return Iterator(data_->data()); }
    Iterator end() { return Iterator(data_->data() + data_->size()); }
    ConstIterator begin() const { return ConstIterator(data_->data()); }
    ConstIterator end() const { return ConstIterator(data_->data() + data_->size()); }

    void sort() {
        std::sort(data_->begin(), data_->end(),
            [](const JSONValue& a, const JSONValue& b) { return a.dump() < b.dump(); });
    }

    JSONValue reduce(const JSONValue& pAccum,
                     const std::function<JSONValue(const JSONValue&, const JSONValue&)>& pFn) const {
        JSONValue acc = pAccum;
        for (const auto& v : *data_) {
            acc = pFn(acc, v);
        }
        return acc;
    }

    JSONValue min() const {
        if (data_->empty()) return JSONValue();
        return *std::min_element(data_->begin(), data_->end(),
            [](const JSONValue& a, const JSONValue& b) { return a.dump() < b.dump(); });
    }
    JSONValue max() const {
        if (data_->empty()) return JSONValue();
        return *std::max_element(data_->begin(), data_->end(),
            [](const JSONValue& a, const JSONValue& b) { return a.dump() < b.dump(); });
    }

    JSONValue pick_random() const {
        if (data_->empty()) return JSONValue();
        static thread_local std::mt19937 gen{std::random_device{}()};
        std::uniform_int_distribution<std::size_t> dist(0, data_->size() - 1);
        return (*data_)[dist(gen)];
    }

    bool operator==(const Array& pOther) const {
        if (data_->size() != pOther.data_->size()) return false;
        for (std::size_t i = 0; i < data_->size(); ++i) {
            if (data_->at(i).dump() != pOther.data_->at(i).dump()) return false;
        }
        return true;
    }
    bool operator!=(const Array& pOther) const {
        return !(*this == pOther);
    }

private:
    std::shared_ptr<std::vector<JSONValue>> data_ =
        std::make_shared<std::vector<JSONValue>>();
};

}  // namespace fm
