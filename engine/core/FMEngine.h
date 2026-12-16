#pragma once
#include "EngineLoop.h"
#include "Logger.h"
#include <audio/Audio.h>

#include <functional>
#include <iomanip>
#include <memory>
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
        // Default to a headless null audio device so the engine is fully
        // functional (and testable) without any audio hardware. A real
        // backend (WebAudio for the Web workflow, platform audio for
        // native) can be injected via setAudioDevice().
        if (!audio_) audio_ = fm::createNullAudioDevice();
        audio_->open();
        log("FM Engine body initialized and started.");
    }

    bool shouldRun() const {
        return loop.shouldRun();
    }

    // Audio subsystem (Step 21). Owns the audio device; expose it so
    // gameplay/UI can create sources and play clips. The device is driven
    // once per tick from the loop's delta time.
    fm::AudioDevice* audio() { return audio_.get(); }
    const fm::AudioDevice* audio() const { return audio_.get(); }

    // Replace the default null (headless) audio device with a custom one.
    void setAudioDevice(std::unique_ptr<fm::AudioDevice> device) {
        audio_ = std::move(device);
    }

    void tick() {
        loop.tick();
        if (audio_) audio_->update(static_cast<float>(loop.getDeltaTime()));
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
    std::unique_ptr<fm::AudioDevice> audio_;

    void log(const std::string& message) const {
        logger.log(LogLevel::Info, "[FM Engine] " + message);
    }

    static std::string formatSeconds(double seconds) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4) << seconds;
        return oss.str();
    }
};
