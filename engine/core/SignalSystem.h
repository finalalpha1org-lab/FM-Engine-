// ============================================================================
// FM Engine — Core: Signal System (Step 27r)
// ----------------------------------------------------------------------------
// Object-level signal/slot system inspired by Godot's Object signals
// (MIT licensed). Signals are named events on objects; slots are
// callbacks that fire when a signal is emitted. Supports multiple
// slots per signal, connection/disconnection, and typed argument
// passing via template parameter packs.
//
//   Signal<Args...>    — a typed signal with connected slots
//   SignalEmitter      — an object that owns no-arg signals
//   Connection         — a handle for disconnecting a specific slot
//
// No engine systems are modified — this is a new core-side facility.
//
// License: MIT (Godot original) / FM Engine.
// ============================================================================
#pragma once

#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fm {

// ============================================================================
// Connection — a handle for disconnecting a slot from a signal
// ============================================================================

// An opaque handle returned by connect(). Pass to disconnect() to
// remove a specific slot from a signal.
class Connection {
public:
    Connection() = default;
    Connection(std::size_t signalId, std::size_t slotId)
        : signalId_(signalId), slotId_(slotId) {}

    bool isValid() const { return signalId_ != 0 && slotId_ != 0; }
    void reset() { signalId_ = 0; slotId_ = 0; }

    std::size_t signalId() const { return signalId_; }
    std::size_t slotId() const { return slotId_; }

private:
    std::size_t signalId_ = 0;
    std::size_t slotId_ = 0;
};

// ============================================================================
// Signal<Args...> — a typed signal with connected slots
// ============================================================================

// A signal holds a collection of slots (callbacks). When emit() is
// called with arguments, all connected slots are invoked with those
// arguments. The signal type is templated on the argument types.
template <typename... Args>
class Signal {
public:
    using Slot = std::function<void(Args...)>;

    explicit Signal(std::string name) : name_(std::move(name)) {
        signalId_ = nextGlobalSignalId();
    }

    // Static counter for signal IDs (works for direct Signal creation
    // and SignalEmitter-managed signals).
    static std::size_t nextGlobalSignalId() {
        static std::size_t counter = 1;
        return counter++;
    }

    const std::string& name() const { return name_; }

    // Assigns a unique signal ID (for Connection matching).
    void setId(std::size_t id) { signalId_ = id; }
    std::size_t id() const { return signalId_; }

    // Connects a slot (callback) to this signal. Returns a Connection
    // handle for later disconnection.
    Connection connect(Slot slot) {
        std::size_t slotId = nextSlotId_++;
        slots_[slotId] = std::move(slot);
        return Connection(signalId_, slotId);
    }

    // Disconnects a specific slot by its Connection handle.
    void disconnect(const Connection& conn) {
        if (conn.signalId() != signalId_) return;
        slots_.erase(conn.slotId());
    }

    // Disconnects all slots.
    void disconnectAll() {
        slots_.clear();
    }

    // Returns the number of connected slots.
    std::size_t slotCount() const { return slots_.size(); }

    bool isConnected() const { return slots_.size() > 0; }

    // Emits the signal: calls all connected slots with the arguments.
    void emit(Args... args) {
        // Copy slots to avoid issues if a slot disconnects during emit.
        std::vector<Slot> snapshot;
        snapshot.reserve(slots_.size());
        for (const auto& [id, slot] : slots_) {
            if (slot) snapshot.push_back(slot);
        }
        for (const auto& slot : snapshot) {
            slot(args...);
        }
    }

private:
    std::string name_;
    std::size_t signalId_ = 0;
    std::size_t nextSlotId_ = 1;
    std::unordered_map<std::size_t, Slot> slots_;
};

// ============================================================================
// SignalEmitter — an object that owns no-arg signals
// ============================================================================

// An object that can define and emit signals. Signals are created by
// name, connected to slots, and emitted to notify connected slots.
// Thread-safe for concurrent connect/disconnect; emit is NOT
// thread-safe (must be called from the same thread as the emitter).
class SignalEmitter {
public:
    SignalEmitter() = default;
    virtual ~SignalEmitter() = default;

    // Creates a no-arg signal with the given name (or retrieves
    // existing one). Returns a pointer to the Signal; nullptr if
    // name is empty.
    Signal<>* createSignal(const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = signals_.find(name);
        if (it != signals_.end()) {
            return &it->second;
        }
        auto result = signals_.emplace(name, Signal<>(name));
        auto* signal = &result.first->second;
        signal->setId(nextSignalId_++);
        return signal;
    }

    // Gets an existing no-arg signal by name. Returns nullptr if not
    // found.
    Signal<>* getSignal(const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = signals_.find(name);
        if (it != signals_.end()) {
            return &it->second;
        }
        return nullptr;
    }

    const Signal<>* getSignal(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = signals_.find(name);
        if (it != signals_.end()) {
            return &it->second;
        }
        return nullptr;
    }

    // Checks if a signal with the given name exists.
    bool hasSignal(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return signals_.find(name) != signals_.end();
    }

    // Removes a signal and disconnects all its slots.
    void removeSignal(const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = signals_.find(name);
        if (it != signals_.end()) {
            it->second.disconnectAll();
            signals_.erase(it);
        }
    }

    // Removes all signals.
    void clearSignals() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [name, signal] : signals_) {
            signal.disconnectAll();
        }
        signals_.clear();
    }

    // Returns the number of signals.
    std::size_t signalCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return signals_.size();
    }

    // Returns the names of all signals.
    std::vector<std::string> signalNames() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> names;
        names.reserve(signals_.size());
        for (const auto& [name, _] : signals_) {
            names.push_back(name);
        }
        return names;
    }

protected:
    mutable std::mutex mutex_;
    std::unordered_map<std::string, Signal<>> signals_;
    std::size_t nextSignalId_ = 1;
};

} // namespace fm
