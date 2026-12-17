#pragma once
#include <chrono>
#include <functional>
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
};

} // namespace fm
