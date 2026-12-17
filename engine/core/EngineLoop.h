#pragma once
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include <utility>

// FM Engine EngineLoop — reusable timekeeping core.
//
// Measures the real time between ticks (delta time), keeps a running
// total (elapsed time), counts frames, and drives a fixed-timestep
// update loop: accumulated time is spent on fixed-size steps, with a
// clamp so a lag spike cannot run too many steps at once.
//
// The loop is independent of any engine body, so it can drive a game
// loop, an update loop, or any other timed work.

namespace fm {

// ============================================================================
// Profiler — lightweight frame timing scopes.
// Records CPU time spent in named scopes (per tick). Reset each frame.
// ============================================================================
class Profiler {
public:
    void beginScope(const std::string& name) {
        auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lock(mutex_);
        if (!scopeStarts_.empty()) {
            auto& last = scopeStarts_.back();
            scopeTimes_[last.first] +=
                std::chrono::duration<double>(now - last.second).count();
        }
        scopeStarts_.push_back({name, now});
    }

    void endScope() {
        if (scopeStarts_.empty()) return;
        auto now = std::chrono::steady_clock::now();
        auto& last = scopeStarts_.back();
        std::lock_guard<std::mutex> lock(mutex_);
        scopeTimes_[last.first] +=
            std::chrono::duration<double>(now - last.second).count();
        scopeStarts_.pop_back();
    }

    // Returns total time (seconds) spent in a named scope.
    double scopeTime(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = scopeTimes_.find(name);
        return it != scopeTimes_.end() ? it->second : 0.0;
    }

    // Returns a copy of all scope times.
    std::map<std::string, double> allScopeTimes() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return scopeTimes_;
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        scopeStarts_.clear();
        scopeTimes_.clear();
    }

private:
    mutable std::mutex mutex_;
    std::vector<std::pair<std::string, std::chrono::steady_clock::time_point>> scopeStarts_;
    std::map<std::string, double> scopeTimes_;
};

// ============================================================================
// CVar — runtime-tunable configuration variable.
// ============================================================================
class CVar {
public:
    CVar(const std::string& name, double defaultValue)
        : name_(name), value_(defaultValue) {}

    double get() const { return value_; }
    void set(double v) { value_ = v; }

    const std::string& name() const { return name_; }

private:
    std::string name_;
    double value_;
};

// CVar registry — global map of tunable variables.
class CVarRegistry {
public:
    static CVarRegistry& instance() {
        static CVarRegistry inst;
        return inst;
    }

    CVar& getOrCreate(const std::string& name, double defaultValue) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = vars_.find(name);
        if (it != vars_.end()) return it->second;
        auto result = vars_.emplace(name, CVar(name, defaultValue));
        return result.first->second;
    }

    double get(const std::string& name, double fallback = 0.0) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = vars_.find(name);
        return it != vars_.end() ? it->second.get() : fallback;
    }

    void set(const std::string& name, double v) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = vars_.find(name);
        if (it != vars_.end()) it->second.set(v);
    }

private:
    mutable std::mutex mutex_;
    std::map<std::string, CVar> vars_;
};

class EngineLoop {
public:
    // Callback invoked once per fixed step, with the fixed delta time.
    using FixedUpdateCallback = std::function<void(double)>;

    void start() {
        running = true;
        frameCount = 0;
        fixedStepCount = 0;
        deltaTime = 0.0;
        clampedDeltaTime = 0.0;
        alpha = 0.0;
        elapsedTime = 0.0;
        timeAccumulator = 0.0;
        lastTickTime = std::chrono::steady_clock::now();
    }

    bool shouldRun() const { return running; }

    void stop() {
        running = false;
    }

    // Advances the loop by one frame: measures real time, runs as many
    // fixed steps as the accumulated time allows.
    void tick() {
        if (!running) return;

        auto now = std::chrono::steady_clock::now();
        deltaTime = std::chrono::duration<double>(now - lastTickTime).count();
        lastTickTime = now;
        elapsedTime += deltaTime;
        frameCount++;

        // Clamp: never feed more than maxFrameTime into the fixed-step
        // loop, so a lag spike can't make hundreds of steps run at once.
        clampedDeltaTime = deltaTime;
        double frameDelta = clampedDeltaTime;
        if (frameDelta > maxFrameTime) {
            frameDelta = maxFrameTime;
            clampedDeltaTime = maxFrameTime;
        }
        timeAccumulator += frameDelta;

        // Run as many fixed steps as the accumulated time allows.
        while (timeAccumulator >= fixedStep) {
            timeAccumulator -= fixedStep;
            fixedStepCount++;
            if (fixedUpdateCallback) {
                fixedUpdateCallback(fixedStep);
            }
        }

        // Alpha: the interpolation remainder (0.0–1.0). This is the
        // fraction of a fixed step that remains unprocessed, suitable
        // for render-side interpolation between physics states.
        alpha = fixedStep > 0.0 ? timeAccumulator / fixedStep : 0.0;
    }

    // Fixed-step size in seconds (default 1/60 = 60 Hz).
    void setFixedStep(double seconds) {
        if (seconds > 0.0) {
            fixedStep = seconds;
        }
    }

    double getFixedStep() const { return fixedStep; }

    // Upper bound for the time fed into the fixed-step loop in one tick.
    // Protects against lag spikes running too many steps at once.
    void setMaxFrameTime(double seconds) {
        if (seconds > 0.0) {
            maxFrameTime = seconds;
        }
    }

    double getMaxFrameTime() const { return maxFrameTime; }

    void setFixedUpdateCallback(FixedUpdateCallback callback) {
        fixedUpdateCallback = std::move(callback);
    }

    int getFrameCount() const { return frameCount; }
    int getFixedStepCount() const { return fixedStepCount; }
    double getDeltaTime() const { return deltaTime; }
    double getClampedDeltaTime() const { return clampedDeltaTime; }
    double getAlpha() const { return alpha; }
    double getElapsedTime() const { return elapsedTime; }

    Profiler& profiler() { return profiler_; }

private:
    bool running = false;
    int frameCount = 0;
    int fixedStepCount = 0;
    double deltaTime = 0.0;
    double clampedDeltaTime = 0.0;
    double alpha = 0.0;
    double elapsedTime = 0.0;
    double fixedStep = 1.0 / 60.0;
    double maxFrameTime = 0.25;
    double timeAccumulator = 0.0;
    std::chrono::steady_clock::time_point lastTickTime;
    FixedUpdateCallback fixedUpdateCallback;
    Profiler profiler_;
};

} // namespace fm
