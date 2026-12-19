// ============================================================================
// FM Engine — Core: Save / GameState System (Step 27g)
// ----------------------------------------------------------------------------
// A save-game and persistent game-state system. Manages serialized
// game state snapshots, save slots, timestamps, and incremental
// saves. Uses the JSON infrastructure for serialization.
//
//   GameStateEntry  — a named save slot with metadata and payload.
//   SaveSystem      — manages multiple save slots: create, load,
//                     delete, list, auto-save, and manual save.
//
// No engine systems are modified — this is a new core-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "shared/Json.h"

namespace fm {

// ============================================================================
// GameStateEntry — a save slot
// ============================================================================

// A single save slot: named, timestamped, with a JSON payload string
// that holds the serialized game state.
struct GameStateEntry {
    std::string name;
    std::string payload;       // JSON serialized game state
    std::uint64_t timestamp;   // Unix epoch seconds
    std::uint32_t slotIndex;
    bool isAutoSave = false;

    // Serialize this entry metadata to JSON.
    JsonValue toJson() const {
        std::vector<std::pair<std::string, JsonValue>> pairs = {
            {"name", JsonValue::makeString(name)},
            {"payload", JsonValue::makeString(payload)},
            {"timestamp", JsonValue::makeNumber(static_cast<double>(timestamp))},
            {"slotIndex", JsonValue::makeNumber(static_cast<double>(slotIndex))},
            {"isAutoSave", JsonValue::makeBool(isAutoSave)},
        };
        return JsonValue::makeObject(std::move(pairs));
    }

    static GameStateEntry fromJson(const JsonValue& j) {
        GameStateEntry entry;
        if (j.type() != JsonValue::Type::Object) return entry;
        for (const auto& [key, val] : j.asObject()) {
            if (key == "name" && val.type() == JsonValue::Type::String)
                entry.name = val.asString();
            else if (key == "payload" && val.type() == JsonValue::Type::String)
                entry.payload = val.asString();
            else if (key == "timestamp" && val.type() == JsonValue::Type::Number)
                entry.timestamp = static_cast<std::uint64_t>(val.asNumber());
            else if (key == "slotIndex" && val.type() == JsonValue::Type::Number)
                entry.slotIndex = static_cast<std::uint32_t>(val.asNumber());
            else if (key == "isAutoSave" && val.type() == JsonValue::Type::Bool)
                entry.isAutoSave = val.asBool();
        }
        return entry;
    }
};

// ============================================================================
// SaveSystem — save slot management
// ============================================================================

// Manages multiple named save slots. Supports create, load, delete,
// list, auto-save, and save-all operations. All payloads are JSON
// strings. Thread-safe for concurrent access.
class SaveSystem {
public:
    static constexpr std::size_t MaxSlots = 10;

    // ---- Save ----

    // Saves a named game state to a slot. Overwrites existing slot.
    // Returns true on success.
    bool save(std::uint32_t slotIndex, const std::string& name,
              const std::string& payload, bool isAutoSave = false) {
        if (slotIndex >= MaxSlots) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        GameStateEntry entry;
        entry.name = name;
        entry.payload = payload;
        entry.timestamp = currentTime();
        entry.slotIndex = slotIndex;
        entry.isAutoSave = isAutoSave;
        slots_[slotIndex] = std::move(entry);
        return true;
    }

    // Saves the current state to the next available slot.
    bool saveToNewSlot(const std::string& name, const std::string& payload) {
        for (std::size_t i = 0; i < MaxSlots; ++i) {
            if (!hasSlot(i)) {
                return save(static_cast<std::uint32_t>(i), name, payload);
            }
        }
        return false; // All slots full.
    }

    // Auto-saves to the auto-save slot (slot 0).
    bool autoSave(const std::string& payload) {
        return save(0, "Auto Save", payload, true);
    }

    // ---- Load ----

    // Loads a game state from a slot. Returns true and sets the
    // payload if the slot exists.
    bool load(std::uint32_t slotIndex, std::string& outPayload) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = slots_.find(slotIndex);
        if (it == slots_.end()) return false;
        outPayload = it->second.payload;
        return true;
    }

    // Loads a full GameStateEntry from a slot.
    bool loadEntry(std::uint32_t slotIndex, GameStateEntry& out) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = slots_.find(slotIndex);
        if (it == slots_.end()) return false;
        out = it->second;
        return true;
    }

    // ---- Delete ----

    bool deleteSlot(std::uint32_t slotIndex) {
        std::lock_guard<std::mutex> lock(mutex_);
        return slots_.erase(slotIndex) > 0;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        slots_.clear();
    }

    // ---- Query ----

    bool hasSlot(std::uint32_t slotIndex) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return slots_.find(slotIndex) != slots_.end();
    }

    std::size_t count() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return slots_.size();
    }

    const GameStateEntry* getEntry(std::uint32_t slotIndex) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = slots_.find(slotIndex);
        return it != slots_.end() ? &it->second : nullptr;
    }

    // Returns all slots in index order.
    std::vector<GameStateEntry> listAll() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<GameStateEntry> result;
        result.reserve(slots_.size());
        for (const auto& [index, entry] : slots_) {
            result.push_back(entry);
        }
        // Sort by slot index.
        std::sort(result.begin(), result.end(),
            [](const GameStateEntry& a, const GameStateEntry& b) {
                return a.slotIndex < b.slotIndex;
            });
        return result;
    }

    // Returns names of all saved slots.
    std::vector<std::string> slotNames() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> result;
        result.reserve(slots_.size());
        for (const auto& [index, entry] : slots_) {
            result.push_back(entry.name);
        }
        return result;
    }

    // Returns the index of the most recently saved slot (highest
    // timestamp), or -1 if no slots exist.
    long latestSlot() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (slots_.empty()) return -1;
        const GameStateEntry* latest = nullptr;
        for (const auto& [index, entry] : slots_) {
            if (!latest || entry.timestamp >= latest->timestamp) {
                latest = &entry;
            }
        }
        return static_cast<long>(latest->slotIndex);
    }

    // ---- Bulk save/load ----

    // Serializes all slots to a JSON string.
    std::string saveAllToJson() const {
        std::vector<JsonValue> entries;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& [index, entry] : slots_) {
                entries.push_back(entry.toJson());
            }
        }
        JsonValue root = JsonValue::makeArray(std::move(entries));
        return serializeJson(root);
    }

    // Loads all slots from a JSON string.
    bool loadAllFromJson(const std::string& jsonText) {
        JsonValue root;
        if (!parseJson(jsonText, root)) return false;
        if (root.type() != JsonValue::Type::Array) return false;

        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& val : root.asArray()) {
            GameStateEntry entry = GameStateEntry::fromJson(val);
            if (entry.slotIndex < MaxSlots) {
                slots_[entry.slotIndex] = std::move(entry);
            }
        }
        return true;
    }

private:
    static std::uint64_t currentTime() {
        return static_cast<std::uint64_t>(::time(nullptr));
    }

    std::map<std::uint32_t, GameStateEntry> slots_;
    mutable std::mutex mutex_;
};

} // namespace fm
