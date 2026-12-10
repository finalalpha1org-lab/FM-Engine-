#pragma once
#include "EngineLoop.h"
#include "Logger.h"
#include <functional>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>

// FM Engine body — the high-level engine object.
//
// Owns a reusable fm::EngineLoop and drives it: tick() advances the
// loop, and all timing state (delta time, fixed timestep, frame and
// fixed-step counters) is delegated to it.
class FMEngine {
public:
    void start() {
        loop.start();
        log("FM Engine body initialized and started.");
    }

    bool shouldRun() const {
        return loop.shouldRun();
    }

    void tick() {
        loop.tick();
        log("Engine tick -> Frame " + std::to_string(loop.getFrameCount()) +
            " | Delta: " + formatSeconds(loop.getDeltaTime()) + "s" +
            " | Total: " + formatSeconds(loop.getElapsedTime()) + "s" +
            " | Fixed steps: " + std::to_string(loop.getFixedStepCount()));
    }

    void stop() {
        loop.stop();
        log("FM Engine stopped cleanly.");
    }

    int getFrameCount() const {
        return loop.getFrameCount();
    }

    // Time passed since the last tick, in seconds.
    double getDeltaTime() const {
        return loop.getDeltaTime();
    }

    // Total time the loop has been running, in seconds.
    double getElapsedTime() const {
        return loop.getElapsedTime();
    }

    // Fixed-step size in seconds (default 1/60 = 60 Hz).
    void setFixedStep(double seconds) {
        loop.setFixedStep(seconds);
    }

    double getFixedStep() const {
        return loop.getFixedStep();
    }

    // Upper bound for the time fed into the fixed-step loop in one tick.
    // Protects against lag spikes running too many steps at once.
    void setMaxFrameTime(double seconds) {
        loop.setMaxFrameTime(seconds);
    }

    double getMaxFrameTime() const {
        return loop.getMaxFrameTime();
    }

    // Callback invoked once per fixed step with the fixed delta time.
    void setFixedUpdateCallback(std::function<void(double)> callback) {
        loop.setFixedUpdateCallback(std::move(callback));
    }

    // Total number of fixed steps run since the loop was started.
    int getFixedStepCount() const {
        return loop.getFixedStepCount();
    }

private:
    fm::EngineLoop loop;
    Logger logger;

    void log(const std::string& message) const {
        logger.log(LogLevel::Info, "[FM Engine] " + message);
    }

    static std::string formatSeconds(double seconds) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4) << seconds;
        return oss.str();
    }
};
