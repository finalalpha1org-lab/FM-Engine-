// ============================================================================
// FM Engine — Profiling System (Step 24)
// ----------------------------------------------------------------------------
// Runtime profiling for CPU frame timing, scoped regions, memory budget
// tracking, and GPU budget tracking. Header-only, thread-safe.
//
// Provides:
//   - Profiler: global profiling state (frame timing, FPS, scoped regions)
//   - ScopeProfiler: RAII timer for named scoped regions
//   - MemoryBudget: tracks allocations against a configurable budget
//   - GPUBudget: tracks GPU resource usage (textures, buffers, draw calls)
//   - ProfilerStats: aggregated statistics for reporting
// ============================================================================
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>

namespace fm {

// ============================================================================
// Profiler — global profiling state
// ============================================================================

class Profiler {
public:
    static Profiler& instance() {
        static Profiler prof;
        return prof;
    }

    // ---- Frame timing ----

    // Marks the start of a frame. Resets frame-level stats.
    void beginFrame() {
        frameStart_ = std::chrono::steady_clock::now();
        frameTime_ = 0.0;
        frameDrawCalls_ = 0;
        frameTriangles_ = 0;
    }

    // Marks the end of a frame. Records frame time and updates stats.
    void endFrame() {
        auto end = std::chrono::steady_clock::now();
        frameTime_ = std::chrono::duration<double>(end - frameStart_).count();

        // Update running stats.
        ++frameCount_;
        fpsEma_ = frameTime_ > 0.0
            ? (1.0 / frameTime_) * 0.1f + fpsEma_ * 0.9f
            : fpsEma_;

        if (frameTime_ > maxFrameTime_) maxFrameTime_ = frameTime_;
        if (minFrameTime_ == 0.0 || frameTime_ < minFrameTime_)
            minFrameTime_ = frameTime_;

        // Accumulate for average.
        totalFrameTime_ += frameTime_;
    }

    // ---- Scoped region timing ----

    void onScopeStart(const std::string& name,
                      std::chrono::steady_clock::time_point start) {
        std::lock_guard<std::mutex> lock(scopeMutex_);
        scopeStarts_[name] = start;
    }

    void onScopeEnd(const std::string& name,
                    std::chrono::steady_clock::time_point start,
                    std::chrono::steady_clock::time_point end) {
        double elapsed = std::chrono::duration<double>(end - start).count();
        std::lock_guard<std::mutex> lock(scopeMutex_);
        scopeStarts_.erase(name);

        auto it = scopeStats_.find(name);
        if (it == scopeStats_.end()) {
            ScopeStat s;
            s.name = name;
            s.lastTime = elapsed;
            s.minTime = elapsed;
            s.maxTime = elapsed;
            s.totalTime = elapsed;
            s.callCount = 1;
            scopeStats_[name] = s;
        } else {
            it->second.lastTime = elapsed;
            it->second.minTime = std::min(it->second.minTime, elapsed);
            it->second.maxTime = std::max(it->second.maxTime, elapsed);
            it->second.totalTime += elapsed;
            it->second.callCount++;
        }
    }

    // ---- Rendering counters ----

    void addDrawCalls(int count) { frameDrawCalls_ += count; }
    void addTriangles(int count) { frameTriangles_ += count; }

    // ---- Stats access ----

    struct ScopeStat {
        std::string name;
        double lastTime = 0.0;    // seconds
        double minTime = 0.0;
        double maxTime = 0.0;
        double totalTime = 0.0;
        int    callCount = 0;
        double avgTime() const {
            return callCount > 0 ? totalTime / callCount : 0.0;
        }
    };

    struct FrameStats {
        double fps = 0.0;
        double frameTime = 0.0;    // seconds
        double minFrameTime = 0.0;
        double maxFrameTime = 0.0;
        double avgFrameTime = 0.0;
        int    drawCalls = 0;
        int    triangles = 0;
        int    frameCount = 0;
    };

    FrameStats getFrameStats() const {
        FrameStats s;
        s.fps = fpsEma_;
        s.frameTime = frameTime_;
        s.minFrameTime = minFrameTime_;
        s.maxFrameTime = maxFrameTime_;
        s.avgFrameTime = frameCount_ > 0 ? totalFrameTime_ / frameCount_ : 0.0;
        s.drawCalls = frameDrawCalls_;
        s.triangles = frameTriangles_;
        s.frameCount = frameCount_;
        return s;
    }

    std::vector<ScopeStat> getScopeStats() const {
        std::lock_guard<std::mutex> lock(scopeMutex_);
        std::vector<ScopeStat> result;
        for (const auto& [name, stat] : scopeStats_) {
            result.push_back(stat);
        }
        // Sort by total time (descending) — hottest regions first.
        std::sort(result.begin(), result.end(),
                  [](const ScopeStat& a, const ScopeStat& b) {
                      return a.totalTime > b.totalTime;
                  });
        return result;
    }

    // Resets all stats.
    void reset() {
        std::lock_guard<std::mutex> lock(scopeMutex_);
        scopeStats_.clear();
        scopeStarts_.clear();
        frameCount_ = 0;
        totalFrameTime_ = 0.0;
        frameTime_ = 0.0;
        minFrameTime_ = 0.0;
        maxFrameTime_ = 0.0;
        fpsEma_ = 0.0;
        frameDrawCalls_ = 0;
        frameTriangles_ = 0;
    }

    // Prints a formatted report to stdout.
    void printReport() const {
        FrameStats fs = getFrameStats();
        std::printf("\n=== Profiler Report ===\n");
        std::printf("Frames: %d\n", fs.frameCount);
        std::printf("FPS: %.1f\n", fs.fps);
        std::printf("Frame Time: %.3f ms (min %.3f, max %.3f, avg %.3f)\n",
                    fs.frameTime * 1000.0,
                    fs.minFrameTime * 1000.0,
                    fs.maxFrameTime * 1000.0,
                    fs.avgFrameTime * 1000.0);
        std::printf("Draw Calls: %d, Triangles: %d\n",
                    fs.drawCalls, fs.triangles);

        auto scopes = getScopeStats();
        if (!scopes.empty()) {
            std::printf("\nScoped Regions:\n");
            std::printf("%-30s %10s %10s %10s %8s\n",
                        "Region", "Last(ms)", "Min(ms)", "Max(ms)", "Calls");
            for (const auto& s : scopes) {
                std::printf("%-30s %10.3f %10.3f %10.3f %8d\n",
                            s.name.c_str(),
                            s.lastTime * 1000.0,
                            s.minTime * 1000.0,
                            s.maxTime * 1000.0,
                            s.callCount);
            }
        }
        std::printf("========================\n\n");
    }

private:
    Profiler() = default;

    std::chrono::steady_clock::time_point frameStart_;
    double frameTime_ = 0.0;
    double fpsEma_ = 0.0;
    double minFrameTime_ = 0.0;
    double maxFrameTime_ = 0.0;
    double totalFrameTime_ = 0.0;
    int    frameCount_ = 0;
    int    frameDrawCalls_ = 0;
    int    frameTriangles_ = 0;

    mutable std::mutex scopeMutex_;
    std::unordered_map<std::string, ScopeStat> scopeStats_;
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> scopeStarts_;
};

// ============================================================================
// Scope profiler — RAII timer for named regions
// ============================================================================

class ScopeProfiler {
public:
    // Starts a scoped region with the given name.
    explicit ScopeProfiler(const std::string& name)
        : name_(name), start_(std::chrono::steady_clock::now()), active_(true) {
        Profiler::instance().onScopeStart(name_, start_);
    }

    // Stops the region and records the elapsed time.
    ~ScopeProfiler() {
        if (active_) stop();
    }

    // Explicitly stop (call manually if not using RAII scope).
    void stop() {
        if (!active_) return;
        auto end = std::chrono::steady_clock::now();
        Profiler::instance().onScopeEnd(name_, start_, end);
        active_ = false;
    }

private:
    std::string name_;
    std::chrono::steady_clock::time_point start_;
    bool active_;
};

// ============================================================================
// Memory Budget — tracks allocations against a configurable budget
// ============================================================================

class MemoryBudget {
public:
    explicit MemoryBudget(std::uint64_t budgetBytes = 0)
        : budgetBytes_(budgetBytes) {}

    void setBudget(std::uint64_t bytes) { budgetBytes_ = bytes; }
    std::uint64_t budget() const { return budgetBytes_; }

    // Records an allocation.
    void recordAllocation(std::uint64_t bytes) {
        std::lock_guard<std::mutex> lock(mutex_);
        currentBytes_ += bytes;
        if (currentBytes_ > peakBytes_) peakBytes_ = currentBytes_;
        ++allocCount_;
    }

    // Records a deallocation.
    void recordDeallocation(std::uint64_t bytes) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (currentBytes_ >= bytes) currentBytes_ -= bytes;
        else currentBytes_ = 0;
        ++freeCount_;
    }

    std::uint64_t currentBytes() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return currentBytes_;
    }

    std::uint64_t peakBytes() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return peakBytes_;
    }

    std::uint64_t budgetUsage() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (budgetBytes_ == 0) return 0;
        return currentBytes_ * 100 / budgetBytes_;
    }

    bool isOverBudget() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return budgetBytes_ > 0 && currentBytes_ > budgetBytes_;
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        currentBytes_ = 0;
        peakBytes_ = 0;
        allocCount_ = 0;
        freeCount_ = 0;
    }

    struct Stats {
        std::uint64_t current = 0;
        std::uint64_t peak = 0;
        std::uint64_t budget = 0;
        std::uint64_t allocCount = 0;
        std::uint64_t freeCount = 0;
        bool overBudget = false;
    };

    Stats getStats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        Stats s;
        s.current = currentBytes_;
        s.peak = peakBytes_;
        s.budget = budgetBytes_;
        s.allocCount = allocCount_;
        s.freeCount = freeCount_;
        s.overBudget = budgetBytes_ > 0 && currentBytes_ > budgetBytes_;
        return s;
    }

private:
    std::uint64_t budgetBytes_ = 0;
    std::uint64_t currentBytes_ = 0;
    std::uint64_t peakBytes_ = 0;
    std::uint64_t allocCount_ = 0;
    std::uint64_t freeCount_ = 0;
    mutable std::mutex mutex_;
};

// ============================================================================
// GPU Budget — tracks GPU resource usage
// ============================================================================

class GPUBudget {
public:
    explicit GPUBudget(std::uint64_t textureBudget = 0,
                       std::uint64_t bufferBudget = 0,
                       int drawCallBudget = 0)
        : textureBudget_(textureBudget),
          bufferBudget_(bufferBudget),
          drawCallBudget_(drawCallBudget) {}

    void setTextureBudget(std::uint64_t bytes) { textureBudget_ = bytes; }
    void setBufferBudget(std::uint64_t bytes) { bufferBudget_ = bytes; }
    void setDrawCallBudget(int count) { drawCallBudget_ = count; }

    // Record texture allocation (bytes).
    void recordTexture(std::uint64_t bytes) {
        std::lock_guard<std::mutex> lock(mutex_);
        textureBytes_ += bytes;
        ++textureCount_;
        if (textureBytes_ > peakTextureBytes_)
            peakTextureBytes_ = textureBytes_;
    }

    // Record buffer allocation (bytes).
    void recordBuffer(std::uint64_t bytes) {
        std::lock_guard<std::mutex> lock(mutex_);
        bufferBytes_ += bytes;
        ++bufferCount_;
        if (bufferBytes_ > peakBufferBytes_)
            peakBufferBytes_ = bufferBytes_;
    }

    // Record a draw call.
    void recordDrawCall() {
        std::lock_guard<std::mutex> lock(mutex_);
        ++drawCalls_;
        if (drawCalls_ > peakDrawCalls_) peakDrawCalls_ = drawCalls_;
    }

    void resetFrame() {
        std::lock_guard<std::mutex> lock(mutex_);
        drawCalls_ = 0;
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        textureBytes_ = 0;
        bufferBytes_ = 0;
        textureCount_ = 0;
        bufferCount_ = 0;
        drawCalls_ = 0;
        peakTextureBytes_ = 0;
        peakBufferBytes_ = 0;
        peakDrawCalls_ = 0;
    }

    std::uint64_t textureBytes() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return textureBytes_;
    }
    std::uint64_t bufferBytes() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return bufferBytes_;
    }
    int drawCalls() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return drawCalls_;
    }

    bool isTextureOverBudget() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return textureBudget_ > 0 && textureBytes_ > textureBudget_;
    }
    bool isBufferOverBudget() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return bufferBudget_ > 0 && bufferBytes_ > bufferBudget_;
    }
    bool isDrawCallOverBudget() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return drawCallBudget_ > 0 && drawCalls_ > drawCallBudget_;
    }

    struct Stats {
        std::uint64_t textureBytes = 0;
        std::uint64_t peakTextureBytes = 0;
        std::uint64_t bufferBytes = 0;
        std::uint64_t peakBufferBytes = 0;
        std::uint64_t textureCount = 0;
        std::uint64_t bufferCount = 0;
        int drawCalls = 0;
        int peakDrawCalls = 0;
        bool textureOver = false;
        bool bufferOver = false;
        bool drawCallOver = false;
    };

    Stats getStats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        Stats s;
        s.textureBytes = textureBytes_;
        s.peakTextureBytes = peakTextureBytes_;
        s.bufferBytes = bufferBytes_;
        s.peakBufferBytes = peakBufferBytes_;
        s.textureCount = textureCount_;
        s.bufferCount = bufferCount_;
        s.drawCalls = drawCalls_;
        s.peakDrawCalls = peakDrawCalls_;
        s.textureOver = textureBudget_ > 0 && textureBytes_ > textureBudget_;
        s.bufferOver = bufferBudget_ > 0 && bufferBytes_ > bufferBudget_;
        s.drawCallOver = drawCallBudget_ > 0 && drawCalls_ > drawCallBudget_;
        return s;
    }

private:
    std::uint64_t textureBudget_ = 0;
    std::uint64_t bufferBudget_ = 0;
    int drawCallBudget_ = 0;

    std::uint64_t textureBytes_ = 0;
    std::uint64_t bufferBytes_ = 0;
    std::uint64_t peakTextureBytes_ = 0;
    std::uint64_t peakBufferBytes_ = 0;
    std::uint64_t textureCount_ = 0;
    std::uint64_t bufferCount_ = 0;
    int drawCalls_ = 0;
    int peakDrawCalls_ = 0;
    mutable std::mutex mutex_;
};

} // namespace fm
