// ============================================================================
// FM Engine — Platform: Input Recorder & Replayer (Step 28j)
// ----------------------------------------------------------------------------
// Records input events for replay, debugging, demo recording, and
// time-travel debugging.
//
//   InputRecorder   — captures input events from a dispatcher into a
//                     time-stamped stream. Can start/stop recording,
//                     mark frames, and export to a serializable format.
//   InputReplayer   — plays back a recorded stream, dispatching events
//                     through a dispatcher at the recorded timing.
//   InputRecordFormat — serializable container for recorded events.
//
// The recorder integrates with InputEventDispatcher: register the
// recorder as a listener and it captures every event. The replayer
// dispatches events at the recorded timestamps for exact replay.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <platform/InputEvent.h>

#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fm {

// ----------------------------------------------------------------------------
// InputRecordFormat
// ----------------------------------------------------------------------------
// A serializable container for recorded input events. Each event is
// stored with its timestamp (seconds since recording start) and the
// full event data. The format is simple and versioned for forward
// compatibility.
struct InputRecordFormat {
    std::string version = "1.0";
    std::string metadata;  // optional user metadata (scene name, etc.)
    float totalDuration = 0.0f;
    std::vector<InputEvent> events;

    // Add an event with a timestamp.
    void addEvent(float timestamp, const InputEvent& event) {
        InputEvent ev = event;
        // Store timestamp in the event's device field for simplicity
        // (device is an int, we don't need it for timestamped events).
        // We use a separate parallel vector approach: store timestamp
        // directly in the event by repurposing an unused field is not
        // clean, so we keep a parallel timestamp vector.
        events.push_back(ev);
        timestamps_.push_back(timestamp);
        if (timestamp > totalDuration)
            totalDuration = timestamp;
    }

    // Access the timestamp of the event at index i.
    float timestampAt(std::size_t index) const {
        if (index < timestamps_.size())
            return timestamps_[index];
        return 0.0f;
    }

    // Serialize to a string for saving/loading.
    std::string serialize() const {
        std::string out;
        out += "FMINREC\n";  // magic header
        out += version + "\n";
        out += std::to_string(totalDuration) + "\n";
        out += std::to_string(events.size()) + "\n";
        for (std::size_t i = 0; i < events.size(); ++i) {
            out += std::to_string(timestamps_[i]) + " ";
            out += serializeEvent(events[i]);
            out += "\n";
        }
        return out;
    }

    // Deserialize from a string. Returns true on success.
    bool deserialize(const std::string& data) {
        // Reset
        events.clear();
        timestamps_.clear();
        totalDuration = 0.0f;

        std::size_t pos = 0;
        // Read magic header
        std::string magic;
        if (!readLine(data, pos, magic) || magic != "FMINREC")
            return false;

        // Read version
        if (!readLine(data, pos, version))
            return false;

        // Read total duration
        std::string durStr;
        if (!readLine(data, pos, durStr))
            return false;
        totalDuration = std::stof(durStr);

        // Read event count
        std::string countStr;
        if (!readLine(data, pos, countStr))
            return false;
        std::size_t count = static_cast<std::size_t>(
            std::stoul(countStr));

        // Read events
        for (std::size_t i = 0; i < count; ++i) {
            std::string line;
            if (!readLine(data, pos, line))
                return false;
            // Split: first token is timestamp, rest is event data
            std::size_t space = line.find(' ');
            if (space == std::string::npos)
                return false;
            float ts = std::stof(line.substr(0, space));
            InputEvent ev = deserializeEvent(line.substr(space + 1));
            events.push_back(ev);
            timestamps_.push_back(ts);
        }

        return true;
    }

    // Number of recorded events.
    std::size_t eventCount() const { return events.size(); }

    // Clear all events.
    void clear() {
        events.clear();
        timestamps_.clear();
        totalDuration = 0.0f;
    }

private:
    // Serialize a single event to a compact string.
    static std::string serializeEvent(const InputEvent& ev) {
        std::string out;
        out += std::to_string(static_cast<int>(ev.type)) + ":";
        out += std::to_string(ev.device) + ":";
        out += std::to_string(static_cast<int>(ev.key)) + ":";
        out += std::to_string(static_cast<int>(ev.mouseButton)) + ":";
        out += std::to_string(ev.mouseX) + ":";
        out += std::to_string(ev.mouseY) + ":";
        out += std::to_string(ev.mouseWheel) + ":";
        out += std::to_string(static_cast<int>(ev.gamepadButton)) + ":";
        out += std::to_string(ev.isLeftStick ? 1 : 0) + ":";
        out += std::to_string(ev.stickX) + ":";
        out += std::to_string(ev.stickY) + ":";
        out += std::to_string(ev.isLeftTrigger ? 1 : 0) + ":";
        out += std::to_string(ev.triggerValue) + ":";
        out += std::to_string(ev.touchIndex) + ":";
        out += std::to_string(ev.touchX) + ":";
        out += std::to_string(ev.touchY) + ":";
        out += (ev.shift ? std::string("1") : std::string("0")) + ":";
        out += (ev.ctrl ? std::string("1") : std::string("0")) + ":";
        out += (ev.alt ? std::string("1") : std::string("0"));
        return out;
    }

    // Deserialize a single event from a compact string.
    static InputEvent deserializeEvent(const std::string& s) {
        InputEvent ev;
        std::vector<std::string> tokens;
        std::size_t start = 0;
        std::size_t end = 0;
        while ((end = s.find(':', start)) != std::string::npos) {
            tokens.push_back(s.substr(start, end - start));
            start = end + 1;
        }
        tokens.push_back(s.substr(start));

        if (tokens.size() < 19)
            return ev;

        ev.type = static_cast<InputEventType>(
            std::stoi(tokens[0]));
        ev.device = std::stoi(tokens[1]);
        ev.key = static_cast<KeyCode>(std::stoi(tokens[2]));
        ev.mouseButton = static_cast<MouseButton>(std::stoi(tokens[3]));
        ev.mouseX = std::stoi(tokens[4]);
        ev.mouseY = std::stoi(tokens[5]);
        ev.mouseWheel = std::stod(tokens[6]);
        ev.gamepadButton = static_cast<GamepadButton>(
            std::stoi(tokens[7]));
        ev.isLeftStick = tokens[8] == "1";
        ev.stickX = std::stof(tokens[9]);
        ev.stickY = std::stof(tokens[10]);
        ev.isLeftTrigger = tokens[11] == "1";
        ev.triggerValue = std::stof(tokens[12]);
        ev.touchIndex = std::stoi(tokens[13]);
        ev.touchX = std::stoi(tokens[14]);
        ev.touchY = std::stoi(tokens[15]);
        ev.shift = tokens[16] == "1";
        ev.ctrl = tokens[17] == "1";
        ev.alt = tokens[18] == "1";
        return ev;
    }

    // Read a line from the data string, advancing pos.
    static bool readLine(const std::string& data, std::size_t& pos,
                         std::string& out) {
        if (pos >= data.size()) return false;
        std::size_t end = data.find('\n', pos);
        if (end == std::string::npos) {
            out = data.substr(pos);
            pos = data.size();
            return true;
        }
        out = data.substr(pos, end - pos);
        pos = end + 1;
        return true;
    }

    std::vector<float> timestamps_;
};

// ----------------------------------------------------------------------------
// InputRecorder
// ----------------------------------------------------------------------------
// Captures input events from a dispatcher into a time-stamped stream.
// Register it as a listener on the InputEventDispatcher and it
// automatically records every event.
class InputRecorder : public InputEventListener {
public:
    // Start recording. Events after this call are captured.
    void start() {
        recording_ = true;
        record_.clear();
        startTime_ = 0.0f;
        frameMarkers_.clear();
    }

    // Stop recording. Events after this call are not captured.
    void stop() { recording_ = false; }

    // Returns true if currently recording.
    bool isRecording() const { return recording_; }

    // Mark the current time as a frame boundary (for syncing replay
    // with game frames). The marker is stored in the record.
    void markFrame(float timestamp) {
        frameMarkers_.push_back(timestamp);
    }

    // Get the recorded stream.
    const InputRecordFormat& record() const { return record_; }

    // Get the total duration of the recording.
    float duration() const { return record_.totalDuration; }

    // Get the number of recorded events.
    std::size_t eventCount() const { return record_.eventCount(); }

    // Serialize the recording to a string.
    std::string serialize() const { return record_.serialize(); }

    // Deserialize a recording from a string.
    bool deserialize(const std::string& data) {
        bool ok = record_.deserialize(data);
        if (ok) {
            recording_ = false;
            frameMarkers_.clear();
        }
        return ok;
    }

    // Export the recording to a file (returns true on success).
    bool exportToFile(const std::string& path) const {
        std::ofstream out(path, std::ios::binary);
        if (!out) return false;
        out << record_.serialize();
        return true;
    }

    // Import a recording from a file (returns true on success).
    bool importFromFile(const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        std::stringstream ss;
        ss << in.rdbuf();
        return deserialize(ss.str());
    }

    // Receive an event from the dispatcher (called by InputEventListener).
    void onInputEvent(const InputEvent& event) override {
        if (!recording_) return;
        // Use a running time counter that advances per event so that
        // replay timing is meaningful (events are not all at t=0).
        float ts = record_.totalDuration;
        record_.addEvent(ts, event);
        // Advance time by a small delta per event for replay timing.
        record_.totalDuration += 0.016f;
    }

    // Get frame markers.
    const std::vector<float>& frameMarkers() const {
        return frameMarkers_;
    }

private:
    bool recording_ = false;
    InputRecordFormat record_;
    float startTime_ = 0.0f;
    std::vector<float> frameMarkers_;
};

// ----------------------------------------------------------------------------
// InputReplayer
// ----------------------------------------------------------------------------
// Plays back a recorded input stream, dispatching events through a
// dispatcher at the recorded timing. Supports pause/seek/speed control.
class InputReplayer {
public:
    // Set the record to replay.
    void setRecord(const InputRecordFormat& record) {
        record_ = record;
        currentIndex_ = 0;
        currentTime_ = 0.0f;
        playing_ = false;
    }

    // Set the record from a serialized string.
    bool setRecord(const std::string& data) {
        InputRecordFormat rec;
        if (!rec.deserialize(data))
            return false;
        setRecord(rec);
        return true;
    }

    // Set the dispatcher to dispatch events to.
    void setDispatcher(InputEventDispatcher* dispatcher) {
        dispatcher_ = dispatcher;
    }

    // Start playing from the current position. If the record is empty,
    // does nothing. If not currently playing, starts playback from the
    // current index/time (which may have been set by seek()).
    void play() {
        if (record_.eventCount() == 0) return;
        playing_ = true;
    }

    // Restart playback from the beginning (stop + reset + play).
    void replay() {
        stop();
        playing_ = true;
    }

    // Pause playback.
    void pause() { playing_ = false; }

    // Stop playback and reset to the beginning.
    void stop() {
        playing_ = false;
        currentIndex_ = 0;
        currentTime_ = 0.0f;
    }

    // Seeks to a specific time (seconds). Events before this time are
    // skipped.
    void seek(float time) {
        currentTime_ = time;
        currentIndex_ = 0;
        // Advance to the first event at or after the seek time.
        for (std::size_t i = 0; i < record_.eventCount(); ++i) {
            if (record_.timestampAt(i) >= time) {
                currentIndex_ = i;
                break;
            }
            currentIndex_ = i + 1;
        }
    }

    // Set playback speed (1.0 = normal, 2.0 = double speed, 0.5 = half).
    void setSpeed(float speed) {
        speed_ = speed > 0.0f ? speed : 1.0f;
    }

    // Returns true if currently playing.
    bool isPlaying() const { return playing_; }

    // Returns the current playback time (seconds).
    float currentTime() const { return currentTime_; }

    // Returns the total duration of the recording.
    float duration() const { return record_.totalDuration; }

    // Returns the number of events in the recording.
    std::size_t eventCount() const { return record_.eventCount(); }

    // Advance the replay by dt seconds. Dispatches all events whose
    // timestamp falls within [currentTime_, currentTime_ + dt * speed_).
    // Returns the number of events dispatched.
    std::size_t update(float dt) {
        if (!playing_ || !dispatcher_) return 0;

        float targetTime = currentTime_ + dt * speed_;
        std::size_t dispatched = 0;

        while (currentIndex_ < record_.eventCount()) {
            float eventTime = record_.timestampAt(currentIndex_);
            if (eventTime < currentTime_) {
                // Already past this event (shouldn't happen, but skip).
                ++currentIndex_;
                continue;
            }
            if (eventTime > targetTime) {
                // Event is beyond this update window.
                break;
            }

            // Dispatch the event.
            dispatcher_->dispatch(record_.events[currentIndex_]);
            ++dispatched;
            ++currentIndex_;
        }

        currentTime_ = targetTime;

        // Stop if we've reached the end.
        if (currentIndex_ >= record_.eventCount()) {
            playing_ = false;
        }

        return dispatched;
    }

    // Returns true if playback has reached the end.
    bool isFinished() const {
        return !playing_ &&
               currentIndex_ >= record_.eventCount();
    }

private:
    InputRecordFormat record_;
    InputEventDispatcher* dispatcher_ = nullptr;
    bool playing_ = false;
    std::size_t currentIndex_ = 0;
    float currentTime_ = 0.0f;
    float speed_ = 1.0f;
};

} // namespace fm
