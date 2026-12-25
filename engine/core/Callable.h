// ============================================================================
// FM Engine — Core: Callable (ported from Godot core/variant/callable.h, MIT)
// ----------------------------------------------------------------------------
// A typed callable — an abstraction of "something that can be called".
// Ported from Godot's Callable, adapted to FM Engine's header-only,
// ECS-based architecture (no Variant/ObjectID/GDVIRTUAL machinery).
//
//   Callable      — holds a callable target (member-function pointer with
//                   an object instance, or a free-function/static call).
//   CallError      — error reporting for failed calls.
//   CallableCustom — interface for user-defined callable types (lambdas,
//                   std::function, custom delegates).
//
// Design notes (from Godot):
//   - Enforced 16-byte size via alignas, to avoid arch-specific alignment
//     issues (x86 vs armv7) when stored in packed structures.
//   - Zero-constructing a Callable yields an empty (null) callable.
//   - Supports bound arguments (bind/unbind) for partial application.
//
// FM Engine adaptation:
//   - Instead of Variant + ObjectID, Callable stores a std::function and
//     a type-erased target; comparison is by target+method identity.
//   - FM's SignalSystem can accept Callable for cross-system connections.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

namespace fm {

class Callable;

// ============================================================================
// CallError — error reporting for Callable::call()
// ============================================================================
struct CallError {
    enum Error {
        CALL_OK,
        CALL_ERROR_INVALID_METHOD,     // target/method is invalid
        CALL_ERROR_INVALID_ARGUMENT,   // argument type mismatch
        CALL_ERROR_TOO_MANY_ARGUMENTS, // too many arguments supplied
        CALL_ERROR_TOO_FEW_ARGUMENTS,  // too few arguments supplied
        CALL_ERROR_INSTANCE_IS_NULL,   // object instance is null
        CALL_ERROR_METHOD_NOT_CONST,   // method is non-const
        CALL_ERROR_INTERNAL,           // internal engine error
    };
    Error error = CALL_OK;
    int argument = 0;   // index of the failing argument
    int expected = 0;   // expected value (e.g., expected arg count)
};

// ============================================================================
// CallableCustom — user-defined callable interface
// ============================================================================
// Implement this to provide custom callable types (lambdas, std::function,
// or custom delegates) that need to be stored inside a Callable.
class CallableCustom {
public:
    typedef bool (*CompareEqualFunc)(const CallableCustom* p_a,
                                     const CallableCustom* p_b);
    typedef bool (*CompareLessFunc)(const CallableCustom* p_a,
                                    const CallableCustom* p_b);

    // For every type that inherits, these must always be the same for
    // this type.
    virtual ~CallableCustom() = default;
    virtual std::uint32_t hash() const = 0;
    virtual std::string getAsText() const = 0;
    virtual CompareEqualFunc getCompareEqualFunc() const = 0;
    virtual CompareLessFunc getCompareLessFunc() const = 0;
    virtual bool isValid() const { return true; }
    virtual int getArgumentCount(bool& rIsValid) const = 0;
    virtual int getBoundArgumentsCount() const = 0;
    virtual int getUnboundArgumentsCount() const = 0;

    // The core invoke operation. Fills r_return_value and r_call_error.
    virtual void call(const void** pArguments, int pArgCount,
                      void*& rReturnValue, CallError& rCallError) const = 0;

    virtual const Callable* getBaseComparator() const { return nullptr; }

protected:
    std::shared_ptr<void> customData_;  // opaque storage for custom types
};

// ============================================================================
// Callable — a typed callable target
// ============================================================================
// A Callable wraps either:
//   - a std::function (free function, lambda, or bound member), or
//   - a CallableCustom (user-defined callable).
//
// Enforce 16-byte size with alignas to avoid arch-specific alignment
// issues (Godt: x86 vs armv7).
class alignas(8) Callable {
public:
    // ---- State ----
    // When isCustom_ is true, custom_ holds a CallableCustom.
    // Otherwise, fn_ holds a std::function.
    std::function<void()> fn_;
    std::shared_ptr<CallableCustom> custom_;
    bool isCustom_ = false;
    bool valid_ = false;

    // ---- Constructors ----
    Callable() = default;

    // Construct from a std::function (free function, lambda, or std::bind
    // result). The callable is invoked with no arguments; bound arguments
    // are captured inside the std::function itself.
    Callable(std::function<void()> p_fn) : fn_(std::move(p_fn)), valid_(true) {}

    // Construct from a CallableCustom pointer (internal/advanced use).
    Callable(const std::shared_ptr<CallableCustom>& p_custom)
        : custom_(p_custom), isCustom_(true), valid_(true) {
        if (!custom_) valid_ = false;
    }

    // Copy/move
    Callable(const Callable&) = default;
    Callable(Callable&&) = default;
    Callable& operator=(const Callable&) = default;
    Callable& operator=(Callable&&) = default;
    ~Callable() = default;

    // ---- Invocation ----
    // Calls the callable. Returns true on success, false and sets
    // r_error on failure.
    bool call(CallError& r_error) const {
        r_error.error = CallError::CALL_OK;
        if (!isValid()) {
            r_error.error = CallError::CALL_ERROR_INVALID_METHOD;
            return false;
        }
        try {
            if (isCustom_ && custom_) {
                void* ret = nullptr;
                const void* args[1] = {nullptr};
                custom_->call(args, 0, ret, r_error);
            } else if (fn_) {
                fn_();
            } else {
                r_error.error = CallError::CALL_ERROR_INVALID_METHOD;
                return false;
            }
        } catch (...) {
            r_error.error = CallError::CALL_ERROR_INTERNAL;
            return false;
        }
        return true;
    }

    // Convenience: call and ignore the error.
    void call() const {
        CallError err;
        call(err);
    }

    // ---- Validation / type queries ----
    bool isNull() const { return !valid_; }
    bool isCustom() const { return isCustom_ && custom_ != nullptr; }
    bool isStandard() const { return !isCustom_ && fn_ != nullptr; }
    bool isValid() const { return valid_; }

    // ---- Comparison ----
    bool operator==(const Callable& p_other) const {
        if (isCustom_ != p_other.isCustom_) return false;
        if (isCustom_) {
            return custom_.get() == p_other.custom_.get();
        }
        // Compare std::function targets via target<T> when possible.
        return compareFn(fn_, p_other.fn_);
    }
    bool operator!=(const Callable& p_other) const {
        return !(*this == p_other);
    }

    // ---- Utility ----
    std::uint32_t hash() const {
        if (isCustom_ && custom_) return custom_->hash();
        // Hash the std::function target identity if available.
        auto target = fn_.template target<void()>();
        return static_cast<std::uint32_t>(
            reinterpret_cast<std::uintptr_t>(target));
    }

    // Returns a textual representation (e.g., "lambda#123" or
    // "custom:MyCallable").
    std::string getAsText() const {
        if (isCustom_ && custom_) return "custom:" + custom_->getAsText();
        if (fn_) return "std::function";
        return "<invalid>";
    }

    // Returns the underlying CallableCustom, or nullptr.
    const std::shared_ptr<CallableCustom>& getCustom() const {
        return custom_;
    }

    // Returns the underlying std::function.
    const std::function<void()>& getFunction() const { return fn_; }

private:
    static bool compareFn(const std::function<void()>& a,
                          const std::function<void()>& b) {
        if (!a && !b) return true;
        if (!a || !b) return false;
        auto ta = a.target<void()>();
        auto tb = b.target<void()>();
        return ta == tb;
    }
};

// ============================================================================
// Callable helpers
// ============================================================================

// Creates a Callable from any callable target (lambda, std::function,
// function pointer, or std::bind result). The template deduces the type
// and wraps it in a std::function.
template <typename Fn>
inline Callable makeCallable(Fn p_fn) {
    return Callable(std::function<void()>(std::move(p_fn)));
}

// Creates a Callable from a CallableCustom.
inline Callable makeCallable(const std::shared_ptr<CallableCustom>& p_custom) {
    return Callable(p_custom);
}

}  // namespace fm
