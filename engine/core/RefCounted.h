// ============================================================================
// FM Engine — Core: RefCounted + Ref<T> (ported from Godot
// core/object/ref_counted.h, MIT)
// ----------------------------------------------------------------------------
// A reference-counted base class and a typed smart pointer, ported from
// Godot's RefCounted/Ref system, adapted to FM Engine's header-only,
// ECS-based architecture.
//
//   RefCounted  — base class for reference-counted objects. Manages a
//                 refcount with atomic increment/decrement; auto-deletes
//                 when the count reaches zero.
//   Ref<T>      — a typed smart pointer to a RefCounted. Increments the
//                 refcount on assignment, decrements on destruction or
//                 reassignment. Null-safe; nullptr comparisons are
//                 allowed.
//
// Design notes (from Godot):
//   - init_ref() starts the refcount at 1 and returns false if the
//     object was already destroyed (double-init).
//   - reference()/unreference() are the public refcount operations.
//   - Ref<T> uses copy-on-assign: assigning a new pointer first
//     unreferences the old one.
//   - STRICT_CHECKS: nullptr comparisons are deleted to prevent raw
//     nullptr comparison bugs.
//
// FM Engine adaptation:
//   - Uses std::atomic<int> for the refcount (thread-safe).
//   - Ref<T> is a lightweight wrapper (not a full smart pointer) —
//     it does not own the object beyond the refcount.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <atomic>
#include <cstdint>
#include <utility>

namespace fm {

// ============================================================================
// RefCounted — reference-counted base class
// ============================================================================
class RefCounted {
public:
    RefCounted() : refcount_(0), refcountInit_(0) {}

    virtual ~RefCounted() = default;

    // Whether this object is currently referenced (refcount > initial).
    bool isReferenced() const { return refcount_.load() != 1; }

    // Initializes the refcount to 1. Returns false if the object was
    // already destroyed (refcount is already initialized).
    bool initRef() {
        int expected = 0;
        if (refcountInit_.compare_exchange_strong(
                expected, 1)) {
            refcount_.store(1);
            return true;
        }
        return false;
    }

    // Effectively decrements refcount by increasing refcount_init by one
    // (releases one reference without touching refcount). Used internally.
    void deinitRef() {
        refcountInit_.fetch_add(1);
    }

    // Increments the refcount. Returns false if the refcount is at zero
    // (object is being destroyed) and didn't get increased.
    bool reference() {
        int count = refcount_.load();
        while (count > 0) {
            if (refcount_.compare_exchange_weak(count, count + 1)) {
                return true;
            }
        }
        return false;
    }

    // Decrements the refcount. Returns false if the object was already
    // at zero (double-unreference). When the count reaches zero, the
    // object is deleted.
    bool unreference() {
        int count = refcount_.load();
        while (count > 0) {
            if (refcount_.compare_exchange_weak(count, count - 1)) {
                if (count == 1) {
                    delete this;
                }
                return true;
            }
        }
        return false;
    }

    // Returns the current refcount.
    int getReferenceCount() const { return refcount_.load(); }

private:
    std::atomic<int> refcount_;
    std::atomic<int> refcountInit_;  // tracks init state
};

// ============================================================================
// Ref<T> — typed smart pointer to a RefCounted
// ============================================================================
template <typename T>
class Ref {
    T* reference_ = nullptr;

    template <bool Init>
    void refPointer(T* p_refcounted) {
        if (p_refcounted == reference_) return;

        // This will go out of scope and get unref'd.
        Ref cleanup;
        cleanup.reference_ = reference_;
        reference_ = p_refcounted;
        if (reference_) {
            if constexpr (Init) {
                if (!reference_->initRef()) {
                    reference_ = nullptr;
                }
            } else {
                if (!reference_->reference()) {
                    reference_ = nullptr;
                }
            }
        }
    }

public:
    Ref() = default;

    // Construct from a raw pointer (does not take a reference; use
    // Ref<T>::ref() or operator= to actually acquire).
    Ref(T* p_ref) : reference_(p_ref) {}

    // Construct from another Ref (takes a reference).
    Ref(const Ref& p_from) { refPointer<false>(p_from.reference_); }

    // Move constructor
    Ref(Ref&& p_from) noexcept : reference_(p_from.reference_) {
        p_from.reference_ = nullptr;
    }

    ~Ref() {
        if (reference_) {
            reference_->unreference();
        }
    }

    // Assignment: takes a reference to the new target, releases the old.
    Ref& operator=(const Ref& p_from) {
        refPointer<false>(p_from.reference_);
        return *this;
    }

    Ref& operator=(Ref&& p_from) noexcept {
        if (this != &p_from) {
            if (reference_) reference_->unreference();
            reference_ = p_from.reference_;
            p_from.reference_ = nullptr;
        }
        return *this;
    }

    // Assign from a raw pointer (takes a reference).
    Ref& operator=(T* p_ref) {
        refPointer<false>(p_ref);
        return *this;
    }

    // Explicitly take a reference to a raw pointer (use when the raw
    // pointer is newly created and not yet refcounted).
    void ref(T* p_refcounted) { refPointer<true>(p_refcounted); }

    // Explicitly take a reference (object already refcounted).
    void ref(const Ref& p_from) { refPointer<false>(p_from.reference_); }

    // Release the reference.
    void unref() {
        if (reference_) {
            reference_->unreference();
            reference_ = nullptr;
        }
    }

    // ---- Accessors ----
    T* operator*() const { return reference_; }
    T* operator->() const { return reference_; }
    T* get() const { return reference_; }

    // ---- Comparisons ----
    bool operator==(const T* p_ptr) const { return reference_ == p_ptr; }
    bool operator!=(const T* p_ptr) const { return reference_ != p_ptr; }
    bool operator==(const Ref& p_r) const { return reference_ == p_r.reference_; }
    bool operator!=(const Ref& p_r) const { return reference_ != p_r.reference_; }
    bool operator<(const Ref& p_r) const { return reference_ < p_r.reference_; }

    // Null check
    explicit operator bool() const { return reference_ != nullptr; }
    bool isNull() const { return reference_ == nullptr; }
};

// ============================================================================
// Helper: create a Ref from a raw RefCounted pointer (takes initial ref)
// ============================================================================
template <typename T>
Ref<T> makeRef(T* p_refcounted) {
    Ref<T> r;
    r.ref(p_refcounted);
    return r;
}

}  // namespace fm
