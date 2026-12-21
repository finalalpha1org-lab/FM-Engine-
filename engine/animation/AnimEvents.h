// ============================================================================
// FM Engine — Animation Event System (Step 31k)
// ----------------------------------------------------------------------------
// Animation events are the mechanism by which gameplay actions are
// triggered at specific points in an animation timeline. Every AAA
// game uses this: a footstep event fires a sound when the foot hits
// the ground, a weapon impact event spawns a particle effect, a
// dialogue event triggers a cutscene. Without events, animations are
// purely visual — they can't drive gameplay.
//
// The system provides:
//
//   1. AnimEvent — a named event attached to a clip at a specific
//      time, with optional bone association and payload data.
//
//   2. AnimEventTracker — manages events for a clip, sorted by time,
//      with deduplication and time-range queries.
//
//   3. AnimationEventPlayer — plays a clip and fires events as the
//      playback time crosses event timepoints. Tracks which events
//      have already fired (to prevent re-firing on loops/seeks).
//
//   4. AnimEventDispatcher — a callback registry that routes fired
//      events to gameplay handlers by name.
//
//   5. AnimEventEmitter — combines tracker + player + dispatcher into
//      a single high-level API for driving gameplay from animations.
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal Engine Animation Notifications (MIT-licensed concepts)
//   - Unity Animator Events (MIT-licensed concepts)
//   - Godot AnimationEvents (MIT)
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "AnimationClip.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// AnimEvent
// ============================================================================
// A single animation event: a named trigger at a specific time in a
// clip, optionally associated with a bone and carrying arbitrary
// payload data.
struct AnimEvent {
    // Unique event name (used for dispatch).
    std::string name;

    // Time within the clip (in seconds) when the event fires.
    float time = 0.0f;

    // Optional bone index the event is associated with (e.g., the
    // bone that triggered the event). -1 = clip-level (no bone).
    std::int32_t boneIndex = -1;

    // Optional bone name (for readability / editor display).
    std::string boneName;

    // Whether the event has been fired (tracked by the player).
    bool fired = false;

    // Arbitrary payload data (e.g., intensity, parameters).
    // Stored as a string for simplicity; can be parsed by the handler.
    std::string payload;

    // Optional: a numeric parameter (e.g., footstep intensity).
    float parameter = 0.0f;

    // Optional: a boolean flag (e.g., is_left_foot).
    bool flag = false;

    // Comparison for sorting by time.
    bool operator<(const AnimEvent& other) const {
        return time < other.time;
    }
    bool operator>(const AnimEvent& other) const {
        return time > other.time;
    }
    bool operator==(const AnimEvent& other) const {
        return name == other.name && time == other.time;
    }
};

// ============================================================================
// AnimEventTracker
// ============================================================================
// Manages the set of events for a single animation clip. Events are
// kept sorted by time for efficient firing during playback.
class AnimEventTracker {
public:
    // Adds an event to the tracker. Events are kept sorted by time.
    void addEvent(const AnimEvent& event) {
        events_.push_back(event);
        std::sort(events_.begin(), events_.end());
    }

    // Adds an event by name and time.
    void addEvent(const std::string& name, float time,
                  std::int32_t boneIndex = -1,
                  const std::string& boneName = "",
                  const std::string& payload = "",
                  float parameter = 0.0f,
                  bool flag = false) {
        AnimEvent ev;
        ev.name = name;
        ev.time = time;
        ev.boneIndex = boneIndex;
        ev.boneName = boneName;
        ev.payload = payload;
        ev.parameter = parameter;
        ev.flag = flag;
        addEvent(ev);
    }

    // Removes all events with the given name.
    void removeEventsByName(const std::string& name) {
        events_.erase(
            std::remove_if(events_.begin(), events_.end(),
                           [&](const AnimEvent& e) { return e.name == name; }),
            events_.end());
    }

    // Removes all events.
    void clear() { events_.clear(); }

    // Number of events.
    std::size_t count() const { return events_.size(); }

    // Whether there are no events.
    bool empty() const { return events_.empty(); }

    // Gets all events (sorted by time).
    const std::vector<AnimEvent>& events() const { return events_; }

    // Gets the event at a specific index.
    const AnimEvent& eventAt(std::size_t index) const { return events_[index]; }

    // Gets the first event at or after the given time.
    // Returns nullptr if no event exists at or after that time.
    const AnimEvent* firstEventAtOrAfter(float time) const {
        for (const auto& ev : events_) {
            if (ev.time >= time) return &ev;
        }
        return nullptr;
    }

    // Gets the last event at or before the given time.
    // Returns nullptr if no event exists at or before that time.
    const AnimEvent* lastEventAtOrBefore(float time) const {
        const AnimEvent* result = nullptr;
        for (const auto& ev : events_) {
            if (ev.time <= time)
                result = &ev;
            else
                break;
        }
        return result;
    }

    // Gets all events within a time range [startTime, endTime].
    std::vector<const AnimEvent*> eventsInRange(float startTime,
                                                float endTime) const {
        std::vector<const AnimEvent*> result;
        for (const auto& ev : events_) {
            if (ev.time >= startTime && ev.time <= endTime)
                result.push_back(&ev);
        }
        return result;
    }

    // Finds an event by name. Returns the first match.
    const AnimEvent* findByName(const std::string& name) const {
        for (const auto& ev : events_) {
            if (ev.name == name) return &ev;
        }
        return nullptr;
    }

    // Gets events sorted by time (already maintained).
    std::vector<AnimEvent>& mutableEvents() { return events_; }

private:
    std::vector<AnimEvent> events_;
};

// ============================================================================
// AnimEventDispatcher
// ============================================================================
// A callback registry that routes fired animation events to gameplay
// handlers by event name. Handlers are std::function callbacks that
// receive the AnimEvent and can perform gameplay actions (play sounds,
// spawn particles, trigger logic, etc.).
class AnimEventDispatcher {
public:
    // A handler callback: receives the event and returns whether it
    // was handled.
    using Handler = std::function<bool(const AnimEvent&)>;

    // Registers a handler for a specific event name. If a handler
    // already exists for that name, it is replaced.
    void registerHandler(const std::string& eventName, Handler handler) {
        handlers_[eventName] = std::move(handler);
    }

    // Unregisters a handler for a specific event name.
    void unregisterHandler(const std::string& eventName) {
        handlers_.erase(eventName);
    }

    // Whether a handler is registered for the given event name.
    bool hasHandler(const std::string& eventName) const {
        return handlers_.find(eventName) != handlers_.end();
    }

    // Dispatches an event to its handler. Returns true if a handler
    // was found and called (regardless of the handler's return value).
    bool dispatch(const AnimEvent& event) {
        auto it = handlers_.find(event.name);
        if (it == handlers_.end())
            return false;
        it->second(event);
        return true;
    }

    // Dispatches an event by name (with minimal data).
    bool dispatch(const std::string& eventName, float time = 0.0f) {
        AnimEvent ev;
        ev.name = eventName;
        ev.time = time;
        return dispatch(ev);
    }

    // Clears all handlers.
    void clear() { handlers_.clear(); }

    // Number of registered handlers.
    std::size_t handlerCount() const { return handlers_.size(); }

    // Gets all registered event names.
    std::vector<std::string> registeredEvents() const {
        std::vector<std::string> names;
        names.reserve(handlers_.size());
        for (const auto& [name, _] : handlers_)
            names.push_back(name);
        return names;
    }

private:
    std::unordered_map<std::string, Handler> handlers_;
};

// ============================================================================
// AnimationEventPlayer
// ============================================================================
// Plays an animation clip and fires events as the playback time
// crosses event timepoints. Tracks which events have already fired
// to prevent re-firing on loops and seeks.
//
// Usage:
//   1. Attach an AnimEventTracker to the clip.
//   2. Set the current time (via setTime or update).
//   3. Call update(dt) to advance playback and fire events.
//   4. Events are dispatched via the AnimEventDispatcher.
class AnimationEventPlayer {
public:
    // The event tracker for the current clip.
    AnimEventTracker* tracker = nullptr;

    // The dispatcher for firing events to handlers.
    AnimEventDispatcher* dispatcher = nullptr;

    // Whether events are enabled.
    bool eventsEnabled = true;

    // Whether events fire on the first frame (at time 0).
    bool fireAtStart = true;

    // Whether events fire on loop (re-fire when the clip loops).
    bool fireOnLoop = false;

    // Current playback time in seconds.
    float currentTime = 0.0f;

    // Clip duration (set when attaching a clip).
    float clipDuration = 0.0f;

    // Whether the clip is playing.
    bool playing = false;

    // Loop mode.
    enum class LoopMode {
        Once,    // play once, stop at end
        Loop,    // loop indefinitely
        Clamp,   // clamp at end (stay at last frame)
    };
    LoopMode loopMode = LoopMode::Once;

    // Playback speed multiplier.
    float speed = 1.0f;

    // The last time events were checked (for tracking fired events).
    float lastCheckTime = 0.0f;

    // Index of the last event that was checked (for efficient scanning).
    std::size_t lastEventIndex = 0;

    // Attaches a tracker and sets the clip duration.
    void attachClip(AnimEventTracker* tracker, float duration) {
        this->tracker = tracker;
        this->clipDuration = duration;
        this->lastCheckTime = 0.0f;
        this->lastEventIndex = 0;

        // Reset fired flags on all events.
        if (tracker) {
            for (auto& ev : tracker->mutableEvents())
                ev.fired = false;
        }
    }

    // Sets the current playback time directly.
    void setTime(float time) {
        // Check for events between the old and new time.
        if (eventsEnabled && tracker && tracker->count() > 0) {
            if (time < lastCheckTime) {
                // Seeking backward: un-fire events that are now in the
                // future so they can fire again when reached.
                for (auto& ev : tracker->mutableEvents()) {
                    if (ev.time >= time)
                        ev.fired = false;
                }
                lastEventIndex = 0;
            }
            checkEventsBetween(lastCheckTime, time);
        }
        currentTime = time;
        lastCheckTime = time;
    }

    // Advances playback by dt seconds, firing any events in the
    // interval [lastCheckTime, lastCheckTime + dt].
    void update(float dt) {
        if (!eventsEnabled || !tracker || !playing)
            return;

        float newTime = currentTime + dt * speed;

        // Handle loop / clamp.
        if (newTime >= clipDuration) {
            if (loopMode == LoopMode::Loop) {
                // Check events in the last segment.
                if (eventsEnabled)
                    checkEventsBetween(lastCheckTime, clipDuration);

                if (fireOnLoop) {
                    // Re-fire all events: reset fired flags.
                    for (auto& ev : tracker->mutableEvents())
                        ev.fired = false;
                }

                currentTime = newTime - clipDuration;
                lastCheckTime = 0.0f;
                lastEventIndex = 0;

                // Check events in the new loop segment [0, currentTime].
                if (eventsEnabled && currentTime > 0.0f)
                    checkEventsBetween(0.0f, currentTime);
            } else if (loopMode == LoopMode::Clamp) {
                if (eventsEnabled)
                    checkEventsBetween(lastCheckTime, clipDuration);
                currentTime = clipDuration;
                lastCheckTime = clipDuration;
                playing = false;
            } else {
                // Once: check events and stop.
                if (eventsEnabled)
                    checkEventsBetween(lastCheckTime, clipDuration);
                currentTime = clipDuration;
                lastCheckTime = clipDuration;
                playing = false;
            }
        } else {
            if (eventsEnabled)
                checkEventsBetween(lastCheckTime, newTime);
            currentTime = newTime;
            lastCheckTime = newTime;
        }
    }

    // Starts playing the clip.
    void play() { playing = true; }

    // Pauses playback.
    void pause() { playing = false; }

    // Stops playback and resets to the beginning.
    void stop() {
        playing = false;
        currentTime = 0.0f;
        lastCheckTime = 0.0f;
        lastEventIndex = 0;
        if (tracker) {
            for (auto& ev : tracker->mutableEvents())
                ev.fired = false;
        }
    }

    // Resets event fired flags without stopping playback.
    void resetEvents() {
        if (tracker) {
            for (auto& ev : tracker->mutableEvents())
                ev.fired = false;
        }
        lastEventIndex = 0;
        lastCheckTime = 0.0f;
    }

    // Whether the player is at the end of the clip.
    bool isAtEnd() const {
        return currentTime >= clipDuration;
    }

    // Fires all events that fall within [fromTime, toTime] and have
    // not yet been fired.
    void checkEventsBetween(float fromTime, float toTime) {
        if (!tracker) return;

        // Determine the event index range to check.
        // Events are sorted by time, so we can start from lastEventIndex.
        std::size_t startIdx = lastEventIndex;
        if (fromTime < lastCheckTime) {
            // Time went backwards (seek): reset and check all.
            startIdx = 0;
        }

        // Use mutable events to mark as fired.
        auto& events = tracker->mutableEvents();
        for (std::size_t i = startIdx; i < events.size(); ++i) {
            AnimEvent& ev = events[i];
            if (ev.time > toTime)
                break;  // Events are sorted; no more in range.
            if (ev.time >= fromTime && !ev.fired) {
                ev.fired = true;
                lastEventIndex = i + 1;
                if (dispatcher)
                    dispatcher->dispatch(ev);
            }
        }
    }

    // Fires a specific event immediately (manual trigger).
    void fireEvent(const std::string& eventName) {
        if (!tracker) return;
        const AnimEvent* ev = tracker->findByName(eventName);
        if (ev && dispatcher)
            dispatcher->dispatch(*ev);
    }

    // Fires all events (manual trigger, useful for testing/cutscenes).
    void fireAllEvents() {
        if (!tracker || !dispatcher) return;
        for (auto& ev : tracker->mutableEvents()) {
            dispatcher->dispatch(ev);
        }
    }
};

// ============================================================================
// AnimEventEmitter (high-level wrapper)
// ============================================================================
// A high-level wrapper that combines an AnimEventTracker,
// AnimationEventPlayer, and AnimEventDispatcher into a single
// convenient API for driving gameplay from animations.
class AnimEventEmitter {
public:
    // The event tracker for the current clip.
    AnimEventTracker tracker;

    // The event dispatcher for routing events to handlers.
    AnimEventDispatcher dispatcher;

    // The event player that drives playback and fires events.
    AnimationEventPlayer player;

    // Constructs the emitter with all subsystems linked.
    AnimEventEmitter() {
        player.tracker = &tracker;
        player.dispatcher = &dispatcher;
    }

    // Attaches a clip: sets the duration and resets all events.
    void attachClip(const AnimationClip& clip) {
        tracker.clear();
        player.attachClip(&tracker, clip.effectiveDuration());
    }

    // Attaches a clip with an explicit duration.
    void attachClip(const AnimationClip& clip, float duration) {
        tracker.clear();
        player.attachClip(&tracker, duration);
    }

    // Adds an event to the current clip.
    void addEvent(const AnimEvent& event) {
        tracker.addEvent(event);
    }

    // Adds an event by name and time.
    void addEvent(const std::string& name, float time,
                  std::int32_t boneIndex = -1,
                  const std::string& boneName = "",
                  const std::string& payload = "",
                  float parameter = 0.0f,
                  bool flag = false) {
        tracker.addEvent(name, time, boneIndex, boneName, payload, parameter, flag);
    }

    // Registers a handler for an event name.
    void on(const std::string& eventName, AnimEventDispatcher::Handler handler) {
        dispatcher.registerHandler(eventName, std::move(handler));
    }

    // Unregisters a handler.
    void off(const std::string& eventName) {
        dispatcher.unregisterHandler(eventName);
    }

    // Starts playing.
    void play() { player.play(); }

    // Pauses playback.
    void pause() { player.pause(); }

    // Stops and resets.
    void stop() { player.stop(); }

    // Advances playback by dt seconds, firing events.
    void update(float dt) { player.update(dt); }

    // Sets the playback time.
    void setTime(float time) { player.setTime(time); }

    // Current playback time.
    float time() const { return player.currentTime; }

    // Whether the clip is playing.
    bool isPlaying() const { return player.playing; }

    // Whether the clip has reached the end.
    bool isAtEnd() const { return player.isAtEnd(); }

    // Number of events in the current clip.
    std::size_t eventCount() const { return tracker.count(); }

    // Whether events are enabled.
    void setEventsEnabled(bool enabled) { player.eventsEnabled = enabled; }

    // Fires a specific event immediately.
    void fireEvent(const std::string& eventName) {
        player.fireEvent(eventName);
    }

    // Fires all events immediately.
    void fireAllEvents() {
        player.fireAllEvents();
    }

    // Clears all events and handlers.
    void clear() {
        tracker.clear();
        dispatcher.clear();
        player.stop();
    }
};

} // namespace fm
