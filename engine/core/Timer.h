// ============================================================================
// FM Engine — Core: Timer (ported from Godot scene/main/timer.h, MIT)
// ----------------------------------------------------------------------------
// A standalone timer with wait_time, one_shot, and autostart, ported
// from Godot's Timer node, adapted to FM Engine's architecture.
//
//   Timer      — a timer that fires a callback after a wait_time delay.
//                Supports one-shot or repeating modes, autostart, and
//                manual start/stop. Tracks time-left and firing state.
//
// Design notes (from Godot):
//   - wait_time: the delay between fires (seconds).
//   - one_shot: if true, fires once then stops; if false, repeats.
//   - autostart: starts automatically when enabled.
//   - start(p_time): starts with an optional custom wait time.
//   - stop(): stops the timer.
//   - getTimeLeft(): returns remaining time until next fire.
//
// FM Engine adaptation:
//   - Not a Node — a standalone component that the game loop or an ECS
//     system calls update(dt) on each frame.
//   - Uses a callback (std::function) instead of Godot's _notification.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <functional>

namespace fm {

class Timer {
public:
    enum class ProcessMode {
        Idle,        // updated in the idle/process step
        Physics,     // updated in the physics step
        Manual,      // updated manually via update()
    };

    Timer() = default;

    // ---- Settings ----
    void setWaitTime(double pTime) { waitTime_ = pTime; }
    double getWaitTime() const { return waitTime_; }

    void setOneShot(bool pOneShot) { oneShot_ = pOneShot; }
    bool isOneShot() const { return oneShot_; }

    void setAutostart(bool pStart) { autostart_ = pStart; }
    bool hasAutostart() const { return autostart_; }

    void setProcessMode(ProcessMode pMode) { processMode_ = pMode; }
    ProcessMode getProcessMode() const { return processMode_; }

    // ---- Callback ----
    void setTimerProcessCallback(std::function<void()> pCallback) {
        callback_ = std::move(pCallback);
    }
    std::function<void()> getTimerProcessCallback() const { return callback_; }

    // ---- Control ----
    // Starts the timer. If pTime >= 0, overrides wait_time for this run.
    void start(double pTime = -1.0) {
        if (pTime >= 0.0) waitTime_ = pTime;
        timeLeft_ = waitTime_;
        running_ = true;
        fired_ = false;
    }

    void stop() {
        running_ = false;
        timeLeft_ = waitTime_;
        fired_ = false;
    }

    bool isRunning() const { return running_; }
    bool isStopped() const { return !running_; }

    // Returns remaining time until next fire.
    double getTimeLeft() const { return timeLeft_; }

    // ---- Update ----
    // Advances the timer by pDt seconds. Fires the callback when
    // timeLeft reaches zero. In one-shot mode, stops after firing.
    void update(double pDt) {
        if (!running_) return;
        timeLeft_ -= pDt;
        if (timeLeft_ <= 0.0) {
            timeLeft_ = 0.0;
            if (callback_) callback_();
            if (oneShot_) {
                stop();
            } else {
                timeLeft_ = waitTime_;
            }
        }
    }

    // Called when the timer is enabled (autostart check).
    void onEnabled() {
        if (autostart_ && !running_) {
            start();
        }
    }

private:
    double waitTime_ = 1.0;
    bool oneShot_ = false;
    bool autostart_ = false;
    bool running_ = false;
    bool fired_ = false;
    double timeLeft_ = 0.0;
    ProcessMode processMode_ = ProcessMode::Idle;
    std::function<void()> callback_;
};

}  // namespace fm
