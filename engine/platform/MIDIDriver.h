// ============================================================================
// FM Engine — MIDIDriver (port of Godot core/os/midi_driver.*, the
// InputEventMIDI payload, and drivers/alsamidi, drivers/coremidi,
// drivers/winmidi connection handling)
// ----------------------------------------------------------------------------
// Godot (MIT) turns raw MIDI byte streams into InputEventMIDI through a small
// per-device Parser state machine:
//
//   * Real-Time bytes (>= 0xF8) are single-byte messages that may appear
//     anywhere, even in the middle of another message, and pass straight through.
//   * SysEx (0xF0 ... 0xF7) is skipped; any status byte aborts it.
//   * Voice / System Common status bytes start a message; messages with no data
//     are posted immediately.
//   * Data bytes fill the 2-byte buffer; complete messages are posted. Voice
//     messages keep "running status" so further data bytes re-use the status.
//
// Each platform driver (ALSA rawmidi, CoreMIDI, WinMM) opens every input device,
// assigns a device index only to inputs that opened, keeps their names in
// connected_input_names, and feeds bytes from a polling thread (ALSA: 1 ms) or a
// callback into that input's Parser.
//
// FM had no MIDI support. This header adds the Parser (1:1 port), the event
// payload, a driver base with a thread-safe event queue + listener, and
// MIDIDriverMemory — a byte-feeding driver for tests, network MIDI, or a
// platform callback bridge. Real OS backends plug in by subclassing MIDIDriver
// and calling feed(device, bytes).
//
// Extension over Godot: QUARTER_FRAME, SONG_POSITION_POINTER and SONG_SELECT
// payloads are decoded (Godot marks them "not yet implemented") into
// `songPosition` / `quarterFrame` / `song`.
// ============================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace fm {

enum class MIDIMessage : int {
    NONE = 0,
    NOTE_OFF = 0x8,
    NOTE_ON = 0x9,
    AFTERTOUCH = 0xA,
    CONTROL_CHANGE = 0xB,
    PROGRAM_CHANGE = 0xC,
    CHANNEL_PRESSURE = 0xD,
    PITCH_BEND = 0xE,
    SYSTEM_EXCLUSIVE = 0xF0,
    QUARTER_FRAME = 0xF1,
    SONG_POSITION_POINTER = 0xF2,
    SONG_SELECT = 0xF3,
    TUNE_REQUEST = 0xF6,
    TIMING_CLOCK = 0xF8,
    START = 0xFA,
    CONTINUE = 0xFB,
    STOP = 0xFC,
    ACTIVE_SENSING = 0xFE,
    SYSTEM_RESET = 0xFF,
};

inline const char* midiMessageName(MIDIMessage m) {
    switch (m) {
        case MIDIMessage::NONE: return "NONE";
        case MIDIMessage::NOTE_OFF: return "NOTE_OFF";
        case MIDIMessage::NOTE_ON: return "NOTE_ON";
        case MIDIMessage::AFTERTOUCH: return "AFTERTOUCH";
        case MIDIMessage::CONTROL_CHANGE: return "CONTROL_CHANGE";
        case MIDIMessage::PROGRAM_CHANGE: return "PROGRAM_CHANGE";
        case MIDIMessage::CHANNEL_PRESSURE: return "CHANNEL_PRESSURE";
        case MIDIMessage::PITCH_BEND: return "PITCH_BEND";
        case MIDIMessage::SYSTEM_EXCLUSIVE: return "SYSTEM_EXCLUSIVE";
        case MIDIMessage::QUARTER_FRAME: return "QUARTER_FRAME";
        case MIDIMessage::SONG_POSITION_POINTER: return "SONG_POSITION_POINTER";
        case MIDIMessage::SONG_SELECT: return "SONG_SELECT";
        case MIDIMessage::TUNE_REQUEST: return "TUNE_REQUEST";
        case MIDIMessage::TIMING_CLOCK: return "TIMING_CLOCK";
        case MIDIMessage::START: return "START";
        case MIDIMessage::CONTINUE: return "CONTINUE";
        case MIDIMessage::STOP: return "STOP";
        case MIDIMessage::ACTIVE_SENSING: return "ACTIVE_SENSING";
        case MIDIMessage::SYSTEM_RESET: return "SYSTEM_RESET";
    }
    return "?";
}

// InputEventMIDI payload.
struct MIDIEvent {
    int device = 0;
    int channel = 0;
    MIDIMessage message = MIDIMessage::NONE;
    int pitch = 0;
    int velocity = 0;
    int instrument = 0;
    int pressure = 0;
    int controllerNumber = 0;
    int controllerValue = 0;
    // FM extensions (system common payloads).
    int songPosition = 0;  // SONG_POSITION_POINTER, in MIDI beats (16th notes)
    int quarterFrame = 0;  // QUARTER_FRAME raw data byte
    int song = 0;          // SONG_SELECT

    // InputEventMIDI::as_text()
    std::string asText() const {
        return "MIDI Input on Channel=" + std::to_string(channel) +
               " Message=" + std::to_string((int)message);
    }

    // InputEventMIDI::_to_string()
    std::string toString() const {
        std::string ret;
        auto i = [](int v) { return std::to_string(v); };
        switch (message) {
            case MIDIMessage::NOTE_ON:
                ret = "Note On: channel=" + i(channel) + ", pitch=" + i(pitch) + ", velocity=" + i(velocity);
                break;
            case MIDIMessage::NOTE_OFF:
                ret = "Note Off: channel=" + i(channel) + ", pitch=" + i(pitch) + ", velocity=" + i(velocity);
                break;
            case MIDIMessage::PITCH_BEND:
                ret = "Pitch Bend: channel=" + i(channel) + ", pitch=" + i(pitch);
                break;
            case MIDIMessage::CHANNEL_PRESSURE:
                ret = "Channel Pressure: channel=" + i(channel) + ", pressure=" + i(pressure);
                break;
            case MIDIMessage::CONTROL_CHANGE:
                ret = "Control Change: channel=" + i(channel) + ", controller_number=" +
                      i(controllerNumber) + ", controller_value=" + i(controllerValue);
                break;
            default:
                ret = "channel=" + i(channel) + ", message=" + i((int)message) + ", pitch=" + i(pitch) +
                      ", velocity=" + i(velocity) + ", pressure=" + i(pressure) +
                      ", controller_number=" + i(controllerNumber) + ", controller_value=" +
                      i(controllerValue) + ", instrument=" + i(instrument);
        }
        return "InputEventMIDI: " + ret;
    }
};

class MIDIDriver {
public:
    using Listener = std::function<void(const MIDIEvent&)>;

    // Categories of message for parser logic.
    enum class MessageCategory {
        Data,
        Voice,
        SysExBegin,
        SystemCommon,  // excluding System Exclusive Begin/End
        SysExEnd,
        RealTime,
    };

    class Parser {
    public:
        using Sink = std::function<void(int device, std::uint8_t status, const std::uint8_t* data,
                                        std::size_t len)>;

        Parser() = default;
        explicit Parser(int deviceIndex, Sink sink = nullptr)
            : deviceIndex_(deviceIndex), sink_(std::move(sink)) {}

        void setSink(Sink s) { sink_ = std::move(s); }
        int deviceIndex() const { return deviceIndex_; }

        static MessageCategory category(std::uint8_t f) {
            if (f >= 0xf8) return MessageCategory::RealTime;
            if (f >= 0xf0) {
                // SysEx begin/end are System Common messages, but behave very
                // differently, so they get their own categories.
                if (f == 0xf0) return MessageCategory::SysExBegin;
                if (f == 0xf7) return MessageCategory::SysExEnd;
                return MessageCategory::SystemCommon;
            }
            if (f >= 0x80) return MessageCategory::Voice;
            return MessageCategory::Data;
        }

        static MIDIMessage statusToMsgEnum(std::uint8_t status) {
            if (status & 0x80) {
                if (status < 0xf0) return MIDIMessage(status >> 4);
                return MIDIMessage(status);
            }
            return MIDIMessage::NONE;
        }

        static std::size_t expectedData(std::uint8_t status) { return expectedData(statusToMsgEnum(status)); }
        static std::size_t expectedData(MIDIMessage m) {
            switch (m) {
                case MIDIMessage::NOTE_OFF:
                case MIDIMessage::NOTE_ON:
                case MIDIMessage::AFTERTOUCH:
                case MIDIMessage::CONTROL_CHANGE:
                case MIDIMessage::PITCH_BEND:
                case MIDIMessage::SONG_POSITION_POINTER:
                    return 2;
                case MIDIMessage::PROGRAM_CHANGE:
                case MIDIMessage::CHANNEL_PRESSURE:
                case MIDIMessage::QUARTER_FRAME:
                case MIDIMessage::SONG_SELECT:
                    return 1;
                default:
                    return 0;
            }
        }

        // Voice status byte -> channel, otherwise 0.
        static std::uint8_t channel(std::uint8_t status) {
            if (category(status) == MessageCategory::Voice) return status & 0x0f;
            return 0;
        }

        // Push one byte of the MIDI stream.
        void parseFragment(std::uint8_t f) {
            switch (category(f)) {
                case MessageCategory::RealTime:
                    // Single-byte messages that never interrupt others.
                    emit(f, nullptr, 0);
                    break;
                case MessageCategory::SysExBegin:
                    statusByte_ = f;
                    skippingSysEx_ = true;
                    break;
                case MessageCategory::SysExEnd:
                    statusByte_ = 0;
                    skippingSysEx_ = false;
                    break;
                case MessageCategory::Voice:
                case MessageCategory::SystemCommon:
                    skippingSysEx_ = false;  // If we were in SysEx, assume it was aborted.
                    receivedDataLen_ = 0;
                    statusByte_ = 0;
                    if (expectedData(f) > DATA_BUFFER_SIZE) return;
                    if (expectedData(f) == 0) emit(f, nullptr, 0);
                    else statusByte_ = f;
                    break;
                case MessageCategory::Data:
                    // SysEx data is not processed.
                    if (!skippingSysEx_) {
                        const std::size_t expected = expectedData(statusByte_);
                        if (receivedDataLen_ < expected) {
                            dataBuffer_[receivedDataLen_] = f;
                            receivedDataLen_++;
                            if (receivedDataLen_ == expected) {
                                emit(statusByte_, dataBuffer_, expected);
                                receivedDataLen_ = 0;
                                // Voice messages use running status; others clear it.
                                if (category(statusByte_) != MessageCategory::Voice) statusByte_ = 0;
                            }
                        }
                    }
                    break;
            }
        }

        void parse(const std::uint8_t* bytes, std::size_t n) {
            for (std::size_t i = 0; i < n; i++) parseFragment(bytes[i]);
        }

    private:
        void emit(std::uint8_t status, const std::uint8_t* data, std::size_t len) {
            if (sink_) sink_(deviceIndex_, status, data, len);
        }

        static constexpr std::size_t DATA_BUFFER_SIZE = 2;
        int deviceIndex_ = 0;
        Sink sink_;
        std::uint8_t statusByte_ = 0;
        std::uint8_t dataBuffer_[DATA_BUFFER_SIZE] = {0};
        std::size_t receivedDataLen_ = 0;
        bool skippingSysEx_ = false;
    };

    MIDIDriver() = default;
    virtual ~MIDIDriver() = default;
    MIDIDriver(const MIDIDriver&) = delete;
    MIDIDriver& operator=(const MIDIDriver&) = delete;

    static MIDIDriver*& singletonRef() { static MIDIDriver* s = nullptr; return s; }
    static MIDIDriver* getSingleton() { return singletonRef(); }
    void setSingleton() { singletonRef() = this; }

    virtual bool open() = 0;
    virtual void close() = 0;

    std::vector<std::string> getConnectedInputs() const {
        std::lock_guard<std::mutex> g(mutex_);
        return connectedInputNames_;
    }

    // Listener is invoked synchronously from whatever thread feeds bytes.
    void setListener(Listener l) {
        std::lock_guard<std::mutex> g(mutex_);
        listener_ = std::move(l);
    }
    // Queue mode (default on): events are also queued for main-thread polling.
    void setQueueEnabled(bool e) {
        std::lock_guard<std::mutex> g(mutex_);
        queueEnabled_ = e;
    }
    std::vector<MIDIEvent> pollEvents() {
        std::lock_guard<std::mutex> g(mutex_);
        std::vector<MIDIEvent> out(queue_.begin(), queue_.end());
        queue_.clear();
        return out;
    }
    std::size_t pendingEvents() const {
        std::lock_guard<std::mutex> g(mutex_);
        return queue_.size();
    }
    std::size_t droppedEvents() const { return dropped_; }
    void setMaxQueue(std::size_t n) { maxQueue_ = n ? n : 1; }

    // MIDIDriver::send_event: build the event and deliver it. Returns false when
    // the data is shorter than the message needs (Godot's ERR_FAIL_COND).
    bool sendEvent(int deviceIndex, std::uint8_t status, const std::uint8_t* data = nullptr,
                   std::size_t dataLen = 0) {
        const MIDIMessage msg = Parser::statusToMsgEnum(status);
        if (dataLen < Parser::expectedData(msg)) return false;
        MIDIEvent e;
        e.device = deviceIndex;
        e.channel = Parser::channel(status);
        e.message = msg;
        switch (msg) {
            case MIDIMessage::NOTE_OFF:
            case MIDIMessage::NOTE_ON:
                e.pitch = data[0];
                e.velocity = data[1];
                break;
            case MIDIMessage::AFTERTOUCH:
                e.pitch = data[0];
                e.pressure = data[1];
                break;
            case MIDIMessage::CONTROL_CHANGE:
                e.controllerNumber = data[0];
                e.controllerValue = data[1];
                break;
            case MIDIMessage::PROGRAM_CHANGE:
                e.instrument = data[0];
                break;
            case MIDIMessage::CHANNEL_PRESSURE:
                e.pressure = data[0];
                break;
            case MIDIMessage::PITCH_BEND:
                e.pitch = (data[1] << 7) | data[0];
                break;
            case MIDIMessage::SONG_POSITION_POINTER:
                e.songPosition = (data[1] << 7) | data[0];
                break;
            case MIDIMessage::QUARTER_FRAME:
                e.quarterFrame = data[0];
                break;
            case MIDIMessage::SONG_SELECT:
                e.song = data[0];
                break;
            default:
                break;
        }
        deliver(e);
        return true;
    }

protected:
    // Driver-side bookkeeping used by open()/close() implementations.
    int addInput(const std::string& name) {
        std::lock_guard<std::mutex> g(mutex_);
        int idx = (int)parsers_.size();
        connectedInputNames_.push_back(name);
        parsers_.emplace_back(idx, [this](int d, std::uint8_t s, const std::uint8_t* p, std::size_t n) {
            sendEvent(d, s, p, n);
        });
        return idx;
    }
    void clearInputs() {
        std::lock_guard<std::mutex> g(mutex_);
        parsers_.clear();
        connectedInputNames_.clear();
    }
    bool feedInput(int device, const std::uint8_t* bytes, std::size_t n) {
        Parser* p = nullptr;
        {
            std::lock_guard<std::mutex> g(mutex_);
            if (device < 0 || device >= (int)parsers_.size()) return false;
            p = &parsers_[device];
        }
        std::lock_guard<std::mutex> g(feedMutex_);
        p->parse(bytes, n);
        return true;
    }

private:
    void deliver(const MIDIEvent& e) {
        Listener l;
        {
            std::lock_guard<std::mutex> g(mutex_);
            if (queueEnabled_) {
                if (queue_.size() >= maxQueue_) {
                    queue_.pop_front();
                    dropped_++;
                }
                queue_.push_back(e);
            }
            l = listener_;
        }
        if (l) l(e);
    }

    mutable std::mutex mutex_;
    std::mutex feedMutex_;
    std::vector<std::string> connectedInputNames_;
    std::deque<Parser> parsers_;
    std::deque<MIDIEvent> queue_;
    std::size_t maxQueue_ = 4096;
    std::size_t dropped_ = 0;
    bool queueEnabled_ = true;
    Listener listener_;
};

// ----------------------------------------------------------------------------
// MIDIDriverMemory — devices are declared up front; bytes are pushed with
// feed(). Mirrors the ALSA driver's open(): only inputs that "open" get an
// index, so indices stay dense.
// ----------------------------------------------------------------------------
class MIDIDriverMemory : public MIDIDriver {
public:
    struct Port {
        std::string name;
        bool failOpen = false;
    };

    std::vector<Port> ports;

    bool open() override {
        close();
        for (auto& p : ports)
            if (!p.failOpen) addInput(p.name);
        opened_ = true;
        return true;
    }
    void close() override {
        clearInputs();
        opened_ = false;
    }
    bool isOpen() const { return opened_; }

    bool feed(int device, const std::vector<std::uint8_t>& bytes) {
        return feedInput(device, bytes.data(), bytes.size());
    }
    bool feed(int device, const std::uint8_t* bytes, std::size_t n) { return feedInput(device, bytes, n); }

private:
    bool opened_ = false;
};

}  // namespace fm
