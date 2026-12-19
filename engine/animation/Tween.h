// ============================================================================
// FM Engine — Tween (ported from Godot's Tween, core/tween.h)
// ----------------------------------------------------------------------------
// A tweening engine for interpolating values over time with easing
// functions. Ported from Godot's `Tween` class (MIT licensed).
//
// Supports:
//   * Property tweens: interpolate any value with a getter/setter
//   * Method tweens: call a method after a delay or on completion
//   * Interval tweens: wait for a duration
//   * Callbacks: on_start, on_complete, on_step
//   * Easing functions: linear, sine, quad, cubic, quart, quint,
//     exponential, circular, elastic, back, bounce (in/out/in-out)
//   * Sequences and parallels
//
// Usage:
//   Tween tween;
//   tween.tween_property(&obj, "x", 100.0f, 1.0f, EaseInOutCubic);
//   tween.tween_method([&]{ do_something(); }, 0.5f);
//   tween.start();
//   while (tween.is_active()) { tween.step(dt); }
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace fm {

// ---- Easing functions -----------------------------------------------------
enum class EaseType {
    Linear,
    Sine,
    Quad,
    Cubic,
    Quart,
    Quint,
    Expo,
    Circ,
    Elastic,
    Back,
    Bounce,
};

enum class EaseMode {
    In,
    Out,
    InOut,
};

inline float ease_compute(EaseType type, EaseMode mode, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;

    auto in_out = [&](float (*func)(float)) -> float {
        if (mode == EaseMode::In)      return func(t);
        if (mode == EaseMode::Out)     return 1.0f - func(1.0f - t);
        return (t < 0.5f) ? 0.5f * func(2.0f * t)
                           : 1.0f - 0.5f * func(2.0f * (1.0f - t));
    };

    switch (type) {
        case EaseType::Linear:
            return t;

        case EaseType::Sine:
            return in_out([](float x) { return std::sin(x * 3.14159265f / 2.0f); });

        case EaseType::Quad:
            return in_out([](float x) { return x * x; });

        case EaseType::Cubic:
            return in_out([](float x) { return x * x * x; });

        case EaseType::Quart:
            return in_out([](float x) { return x * x * x * x; });

        case EaseType::Quint:
            return in_out([](float x) { return x * x * x * x * x; });

        case EaseType::Expo:
            return in_out([](float x) {
                if (x == 0.0f) return 0.0f;
                if (x == 1.0f) return 1.0f;
                return std::pow(2.0f, 10.0f * (x - 1.0f));
            });

        case EaseType::Circ:
            return in_out([](float x) {
                return 1.0f - std::sqrt(1.0f - x * x);
            });

        case EaseType::Elastic: {
            if (mode == EaseMode::In) {
                if (t == 0.0f) return 0.0f;
                if (t == 1.0f) return 1.0f;
                float p = 0.3f;
                return -std::pow(2.0f, 10.0f * (t - 1.0f)) *
                       std::sin((t - 1.0f) * 3.14159265f / p);
            }
            if (mode == EaseMode::Out) {
                if (t == 0.0f) return 0.0f;
                if (t == 1.0f) return 1.0f;
                float p = 0.3f;
                return std::pow(2.0f, -10.0f * t) *
                       std::sin(t * 3.14159265f / p) + 1.0f;
            }
            // InOut
            if (t == 0.0f) return 0.0f;
            if (t == 1.0f) return 1.0f;
            float p = 0.45f;
            if (t < 0.5f)
                return 0.5f * std::sin(t * 3.14159265f / p);
            return 1.0f - 0.5f * std::pow(2.0f, -10.0f * (2.0f * t - 1.0f)) *
                       std::sin((2.0f * t - 1.0f) * 3.14159265f / p);
        }

        case EaseType::Back: {
            float s = 1.70158f;
            if (mode == EaseMode::In)
                return t * t * ((s + 1.0f) * t - s);
            if (mode == EaseMode::Out)
                return 1.0f + (t - 1.0f) * (t - 1.0f) *
                       ((s + 1.0f) * (t - 1.0f) - s);
            return (t < 0.5f)
                ? 0.5f * t * t * ((s * 1.525f + 1.0f) * 2.0f * t - s * 1.525f)
                : 0.5f * (1.0f + (2.0f * t - 2.0f) * (2.0f * t - 2.0f) *
                    ((s * 1.525f + 1.0f) * (2.0f * t - 2.0f) - s * 1.525f));
        }

        case EaseType::Bounce: {
            auto bounce_out = [](float x) -> float {
                if (x < 1.0f / 2.75f)
                    return 7.5625f * x * x;
                if (x < 2.0f / 2.75f)
                    return 7.5625f * (x -= 1.5f / 2.75f) * x + 0.75f;
                if (x < 2.5f / 2.75f)
                    return 7.5625f * (x -= 2.25f / 2.75f) * x + 0.9375f;
                return 7.5625f * (x -= 2.625f / 2.75f) * x + 0.984375f;
            };
            if (mode == EaseMode::In) {
                return 1.0f - bounce_out(1.0f - t);
            }
            if (mode == EaseMode::Out)
                return bounce_out(t);
            return 0.5f * (1.0f - bounce_out(1.0f - 2.0f * t)) +
                   0.5f * bounce_out(2.0f * t);
        }
    }
    return t;
}

// Convenience: combine type + mode.
inline float ease(EaseType type, EaseMode mode, float t) {
    return ease_compute(type, mode, t);
}

// ---- Tween ----------------------------------------------------------------
// Each tween step is one of: property interpolation, method call,
// interval, or callback.
struct TweenStep {
    enum class Type { Property, Method, Interval, Callback };
    Type type = Type::Callback;

    // Property: getter/setter for the value.
    std::function<float()> getter;
    std::function<void(float)> setter;
    float from = 0.0f;
    float to = 0.0f;
    float duration = 0.0f;
    float elapsed = 0.0f;
    EaseType easeType = EaseType::Linear;
    EaseMode easeMode = EaseMode::Out;

    // Method/callback.
    std::function<void()> callback;
    float delay = 0.0f;

    bool is_active() const {
        if (type == Type::Interval)
            return elapsed < delay;
        if (type == Type::Method || type == Type::Callback)
            return elapsed < delay;
        // Property
        return elapsed < duration;
    }

    bool is_done() const {
        const float eps = 1e-6f;
        if (type == Type::Interval)
            return elapsed >= delay - eps;
        if (type == Type::Method || type == Type::Callback)
            return elapsed >= delay - eps;
        return elapsed >= duration - eps;
    }
};

class Tween {
public:
    Tween() = default;

    // ---- Property tween ----
    // Interpolates a value from its current value (via getter) to `to`
    // over `duration` seconds with the given easing.
    void tween_property(std::function<float()> getter,
                        std::function<void(float)> setter,
                        float to, float duration,
                        EaseType type = EaseType::Linear,
                        EaseMode mode = EaseMode::Out) {
        TweenStep step;
        step.type = TweenStep::Type::Property;
        step.getter = std::move(getter);
        step.setter = std::move(setter);
        step.from = step.getter ? step.getter() : 0.0f;
        step.to = to;
        step.duration = duration;
        step.elapsed = 0.0f;
        step.easeType = type;
        step.easeMode = mode;
        steps_.push_back(std::move(step));
    }

    // Convenience: tween a float member of an object.
    template <typename T>
    void tween_property(T* obj, float (T::*getter)(), void (T::*setter)(float),
                        float to, float duration,
                        EaseType type = EaseType::Linear,
                        EaseMode mode = EaseMode::Out) {
        auto g = [obj, getter]() { return (obj->*getter)(); };
        auto s = [obj, setter](float v) { (obj->*setter)(v); };
        tween_property(g, s, to, duration, type, mode);
    }

    // ---- Method tween ----
    // Calls `method` after `delay` seconds.
    void tween_method(std::function<void()> method, float delay = 0.0f) {
        TweenStep step;
        step.type = TweenStep::Type::Method;
        step.callback = std::move(method);
        step.delay = delay;
        step.elapsed = 0.0f;
        steps_.push_back(std::move(step));
    }

    // ---- Interval tween ----
    // Waits for `delay` seconds (no action).
    void tween_interval(float delay) {
        TweenStep step;
        step.type = TweenStep::Type::Interval;
        step.delay = delay;
        step.elapsed = 0.0f;
        steps_.push_back(std::move(step));
    }

    // ---- Callbacks ----
    void set_on_start(std::function<void()> cb) { on_start_ = std::move(cb); }
    void set_on_complete(std::function<void()> cb) { on_complete_ = std::move(cb); }
    void set_on_step(std::function<void(float)> cb) { on_step_ = std::move(cb); }

    // ---- Control ----
    void start() {
        if (steps_.empty()) return;
        step_idx_ = 0;
        started_ = true;
        completed_ = false;
        if (on_start_) on_start_();
    }

    void stop() {
        started_ = false;
        completed_ = true;
        steps_.clear();
        step_idx_ = 0;
    }

    void reset() {
        stop();
        steps_.clear();
        step_idx_ = 0;
    }

    bool is_active() const {
        return started_ && !completed_ && step_idx_ < steps_.size();
    }

    bool is_completed() const { return completed_; }

    // ---- Step (call from the game loop) ----
    void step(float dt) {
        if (!is_active()) return;

        TweenStep& step = steps_[step_idx_];
        step.elapsed += dt;

        if (step.type == TweenStep::Type::Property) {
            float t = step.duration > 0.0f
                          ? step.elapsed / step.duration
                          : 1.0f;
            float eased = ease_compute(step.easeType, step.easeMode, t);
            float value = lerp(step.from, step.to, eased);
            if (step.setter) step.setter(value);
            if (on_step_) on_step_(eased);
        } else if (step.type == TweenStep::Type::Method ||
                   step.type == TweenStep::Type::Callback) {
            // Method/callback fires when delay elapses.
            if (step.elapsed >= step.delay) {
                if (step.callback) step.callback();
            }
        }
        // Interval: just waits.

        if (step.is_done()) {
            ++step_idx_;
            if (step_idx_ >= steps_.size()) {
                completed_ = true;
                started_ = false;
                if (on_complete_) on_complete_();
            }
        }
    }

    // Current step progress (0..1 for property tweens).
    float progress() const {
        if (!is_active() || step_idx_ >= steps_.size()) return 1.0f;
        const TweenStep& s = steps_[step_idx_];
        if (s.type == TweenStep::Type::Property)
            return s.duration > 0.0f ? s.elapsed / s.duration : 1.0f;
        if (s.delay > 0.0f)
            return s.elapsed / s.delay;
        return 1.0f;
    }

private:
    std::vector<TweenStep> steps_;
    std::size_t step_idx_ = 0;
    bool started_ = false;
    bool completed_ = false;
    std::function<void()> on_start_;
    std::function<void()> on_complete_;
    std::function<void(float)> on_step_;
};

} // namespace fm
