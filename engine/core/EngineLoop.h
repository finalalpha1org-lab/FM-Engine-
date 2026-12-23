#pragma once
#include <algorithm>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Emscripten/Wasm compatibility: std::mutex requires pthread support, which
// the single-threaded web build does not enable. Use the no-op shims from
// WasmCompat.h so the same header compiles cleanly for both native and wasm.
#if defined(__EMSCRIPTEN__)
#include <core/WasmCompat.h>
#define FM_MUTEX fm::NoOpMutex
#define FM_LOCK_GUARD fm::NoOpLockGuard
#else
#include <mutex>
#define FM_MUTEX std::mutex
#define FM_LOCK_GUARD std::lock_guard
#endif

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
// Profiler — production-grade frame timing with scope hierarchy.
//
// Records CPU time spent in named scopes (per frame). Supports nested
// scopes (parent-child hierarchy), automatic frame timing, FPS tracking,
// and hot-spot detection (top slowest scopes).
// ============================================================================
class Profiler {
public:
    void beginFrame() {
        auto now = std::chrono::steady_clock::now();
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        frameStart_ = now;
        frameTime_ = 0.0;
        inFrame_ = true;
        scopeStarts_.clear();
        scopeTimes_.clear();
    }

    void endFrame() {
        auto now = std::chrono::steady_clock::now();
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        if (!scopeStarts_.empty()) {
            while (!scopeStarts_.empty()) {
                auto& last = scopeStarts_.back();
                scopeTimes_[last.first] +=
                    std::chrono::duration<double>(now - last.second).count();
                scopeStarts_.pop_back();
            }
        }
        frameTime_ = std::chrono::duration<double>(now - frameStart_).count();
        frameTimes_.push_back(frameTime_);
        if (frameTimes_.size() > maxFrameHistory_) {
            frameTimes_.pop_front();
        }
        inFrame_ = false;
    }

    void beginScope(const std::string& name) {
        auto now = std::chrono::steady_clock::now();
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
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
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        auto& last = scopeStarts_.back();
        scopeTimes_[last.first] +=
            std::chrono::duration<double>(now - last.second).count();
        scopeStarts_.pop_back();
    }

    double scopeTime(const std::string& name) const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        auto it = scopeTimes_.find(name);
        return it != scopeTimes_.end() ? it->second : 0.0;
    }

    std::map<std::string, double> allScopeTimes() const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        return scopeTimes_;
    }

    std::vector<std::pair<std::string, double>> topScopes(int n = 5) const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        std::vector<std::pair<std::string, double>> entries(scopeTimes_.begin(), scopeTimes_.end());
        std::sort(entries.begin(), entries.end(),
            [](const auto& a, const auto& b) { return a.second > b.second; });
        if (static_cast<int>(entries.size()) > n) entries.resize(n);
        return entries;
    }

    double frameTime() const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        return frameTime_;
    }

    double averageFrameTime() const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        if (frameTimes_.empty()) return 0.0;
        double sum = 0.0;
        for (double t : frameTimes_) sum += t;
        return sum / static_cast<double>(frameTimes_.size());
    }

    double fps() const {
        double avg = averageFrameTime();
        return avg > 0.0 ? 1.0 / avg : 0.0;
    }

    size_t frameCount() const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        return frameTimes_.size();
    }

    void reset() {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        scopeStarts_.clear();
        scopeTimes_.clear();
        frameTimes_.clear();
        frameTime_ = 0.0;
    }

    void setMaxFrameHistory(size_t count) {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        maxFrameHistory_ = count;
        while (frameTimes_.size() > maxFrameHistory_) {
            frameTimes_.pop_front();
        }
    }

private:
    mutable FM_MUTEX mutex_;
    std::vector<std::pair<std::string, std::chrono::steady_clock::time_point>> scopeStarts_;
    std::map<std::string, double> scopeTimes_;
    std::chrono::steady_clock::time_point frameStart_;
    double frameTime_ = 0.0;
    std::deque<double> frameTimes_;
    size_t maxFrameHistory_ = 120;
    bool inFrame_ = false;
};

// ============================================================================
// CVar — runtime-tunable configuration variable.
//
// Supports four types: int, float, bool, string. Each CVar carries a
// description for documentation and a "hidden" flag for internal vars.
// ============================================================================
enum class CVarType { Int, Float, Bool, String };

class CVar {
public:
    CVar(const std::string& name, CVarType type,
         double intValue, double floatValue, bool boolValue,
         const std::string& stringValue,
         const std::string& description = "", bool hidden = false)
        : name_(name), type_(type),
          intValue_(intValue), floatValue_(floatValue),
          boolValue_(boolValue), stringValue_(stringValue),
          description_(description), hidden_(hidden) {}

    const std::string& name() const { return name_; }
    CVarType type() const { return type_; }
    const std::string& description() const { return description_; }
    bool hidden() const { return hidden_; }

    double getInt() const { return intValue_; }
    double getFloat() const { return floatValue_; }
    bool getBool() const { return boolValue_; }
    const std::string& getString() const { return stringValue_; }

    void setInt(double v) { intValue_ = v; }
    void setFloat(double v) { floatValue_ = v; }
    void setBool(bool v) { boolValue_ = v; }
    void setString(const std::string& v) { stringValue_ = v; }

    void setByType(double v) {
        switch (type_) {
            case CVarType::Int:     setInt(v); break;
            case CVarType::Float:   setFloat(v); break;
            case CVarType::Bool:    setBool(v != 0.0); break;
            case CVarType::String:  setString(std::to_string(v)); break;
        }
    }

    double getByType() const {
        switch (type_) {
            case CVarType::Int:     return intValue_;
            case CVarType::Float:   return floatValue_;
            case CVarType::Bool:    return boolValue_ ? 1.0 : 0.0;
            case CVarType::String:  return 0.0;
        }
        return 0.0;
    }

private:
    std::string name_;
    CVarType type_;
    double intValue_;
    double floatValue_;
    bool boolValue_;
    std::string stringValue_;
    std::string description_;
    bool hidden_;
};

// CVar registry — global map of tunable variables.
//
// Provides typed registration, type-aware get/set, description lookup,
// and JSON serialization for saving/restoring configuration.
class CVarRegistry {
public:
    static CVarRegistry& instance() {
        static CVarRegistry inst;
        return inst;
    }

    CVar& registerCVar(const std::string& name, CVarType type,
                       double intValue, double floatValue, bool boolValue,
                       const std::string& stringValue,
                       const std::string& description = "",
                       bool hidden = false) {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        auto it = vars_.find(name);
        if (it != vars_.end()) return it->second;
        auto result = vars_.emplace(name, CVar(name, type,
            intValue, floatValue, boolValue, stringValue, description, hidden));
        return result.first->second;
    }

    CVar& registerFloat(const std::string& name, double value,
                        const std::string& description = "",
                        bool hidden = false) {
        return registerCVar(name, CVarType::Float, 0, value, false, "", description, hidden);
    }

    CVar& registerInt(const std::string& name, double value,
                      const std::string& description = "",
                      bool hidden = false) {
        return registerCVar(name, CVarType::Int, value, 0, false, "", description, hidden);
    }

    CVar& registerBool(const std::string& name, bool value,
                       const std::string& description = "",
                       bool hidden = false) {
        return registerCVar(name, CVarType::Bool, 0, 0, value, "", description, hidden);
    }

    CVar& registerString(const std::string& name, const std::string& value,
                         const std::string& description = "",
                         bool hidden = false) {
        return registerCVar(name, CVarType::String, 0, 0, false, value, description, hidden);
    }

    const CVar* get(const std::string& name) const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        auto it = vars_.find(name);
        return it != vars_.end() ? &it->second : nullptr;
    }

    bool set(const std::string& name, double v) {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        auto it = vars_.find(name);
        if (it == vars_.end()) return false;
        it->second.setByType(v);
        return true;
    }

    bool setString(const std::string& name, const std::string& v) {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        auto it = vars_.find(name);
        if (it == vars_.end()) return false;
        if (it->second.type() == CVarType::String) {
            it->second.setString(v);
            return true;
        }
        return false;
    }

    double getValue(const std::string& name, double fallback = 0.0) const {
        const CVar* cvar = get(name);
        return cvar ? cvar->getByType() : fallback;
    }

    bool getBool(const std::string& name, bool fallback = false) const {
        const CVar* cvar = get(name);
        return cvar ? cvar->getBool() : fallback;
    }

    std::string getString(const std::string& name,
                          const std::string& fallback = "") const {
        const CVar* cvar = get(name);
        return cvar ? cvar->getString() : fallback;
    }

    std::vector<const CVar*> allCVars(bool includeHidden = false) const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        std::vector<const CVar*> result;
        for (const auto& [name, cvar] : vars_) {
            if (!includeHidden && cvar.hidden()) continue;
            result.push_back(&cvar);
        }
        return result;
    }

    std::map<std::string, std::string> exportConfig() const {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        std::map<std::string, std::string> result;
        for (const auto& [name, cvar] : vars_) {
            switch (cvar.type()) {
                case CVarType::Int:
                    result[name] = std::to_string(static_cast<long long>(cvar.getInt()));
                    break;
                case CVarType::Float:
                    result[name] = std::to_string(cvar.getFloat());
                    break;
                case CVarType::Bool:
                    result[name] = cvar.getBool() ? "true" : "false";
                    break;
                case CVarType::String:
                    result[name] = cvar.getString();
                    break;
            }
        }
        return result;
    }

    int importConfig(const std::map<std::string, std::string>& config) {
        int imported = 0;
        for (const auto& [name, value] : config) {
            auto it = vars_.find(name);
            if (it == vars_.end()) continue;
            CVar& cvar = it->second;
            switch (cvar.type()) {
                case CVarType::Int:
                    cvar.setInt(std::stod(value));
                    ++imported;
                    break;
                case CVarType::Float:
                    cvar.setFloat(std::stod(value));
                    ++imported;
                    break;
                case CVarType::Bool:
                    cvar.setBool(value == "true" || value == "1");
                    ++imported;
                    break;
                case CVarType::String:
                    cvar.setString(value);
                    ++imported;
                    break;
            }
        }
        return imported;
    }

    void clear() {
        FM_LOCK_GUARD<FM_MUTEX> lock(mutex_);
        vars_.clear();
    }

private:
    mutable FM_MUTEX mutex_;
    std::map<std::string, CVar> vars_;
};

// ============================================================================
// CVarDashboard — live monitoring view over registered CVars.
// Provides a snapshot of all visible CVars for UI/debugging purposes.
// ============================================================================
class CVarDashboard {
public:
    explicit CVarDashboard(CVarRegistry* registry)
        : registry_(registry) {}

    struct CVarSnapshot {
        std::string name;
        CVarType type;
        std::string valueStr;
        std::string description;
    };

    std::vector<CVarSnapshot> snapshot() const {
        auto cvars = registry_->allCVars(false);
        std::vector<CVarSnapshot> result;
        result.reserve(cvars.size());
        for (const CVar* cvar : cvars) {
            CVarSnapshot snap;
            snap.name = cvar->name();
            snap.type = cvar->type();
            snap.description = cvar->description();
            switch (cvar->type()) {
                case CVarType::Int:     snap.valueStr = std::to_string(static_cast<long long>(cvar->getInt())); break;
                case CVarType::Float:   snap.valueStr = std::to_string(cvar->getFloat()); break;
                case CVarType::Bool:    snap.valueStr = cvar->getBool() ? "true" : "false"; break;
                case CVarType::String:  snap.valueStr = cvar->getString(); break;
            }
            result.push_back(std::move(snap));
        }
        return result;
    }

    std::string formatTable() const {
        auto cvars = snapshot();
        std::string out;
        out += "CVar Dashboard\n";
        out += "----------------------------------------\n";
        for (const auto& snap : cvars) {
            out += "  " + snap.name + " = " + snap.valueStr;
            if (!snap.description.empty()) {
                out += "  (" + snap.description + ")";
            }
            out += "\n";
        }
        out += "----------------------------------------\n";
        return out;
    }

private:
    CVarRegistry* registry_;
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

        if (autoProfile_) {
            profiler_.beginFrame();
        }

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
        if (autoProfile_ && profileFixedSteps_) {
            profiler_.beginScope("FixedSteps");
        }
        while (timeAccumulator >= fixedStep) {
            timeAccumulator -= fixedStep;
            fixedStepCount++;
            if (fixedUpdateCallback) {
                fixedUpdateCallback(fixedStep);
            }
        }
        if (autoProfile_ && profileFixedSteps_) {
            profiler_.endScope();
        }

        // Alpha: the interpolation remainder (0.0–1.0). This is the
        // fraction of a fixed step that remains unprocessed, suitable
        // for render-side interpolation between physics states.
        alpha = fixedStep > 0.0 ? timeAccumulator / fixedStep : 0.0;

        if (autoProfile_) {
            profiler_.endFrame();
        }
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
    bool autoProfile_ = false;
    bool profileFixedSteps_ = true;
public:
    void setAutoProfile(bool enabled) { autoProfile_ = enabled; }
    bool autoProfile() const { return autoProfile_; }
    void setProfileFixedSteps(bool enabled) { profileFixedSteps_ = enabled; }
    Profiler& getProfiler() { return profiler_; }
    const Profiler& getProfiler() const { return profiler_; }
};

} // namespace fm
