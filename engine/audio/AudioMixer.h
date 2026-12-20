// ============================================================================
// FM Engine — Audio: Mixer / Bus System (Step 27j)
// ----------------------------------------------------------------------------
// A hierarchical audio mixing system that groups AudioSources into
// named buses with independent volume, mute, and solo controls.
// Buses can be organized into a master tree (e.g., Master → {Music,
// SFX, Voice, Ambient}), each with its own gain and routing.
//
//   AudioBus        — a named mix bus: volume, mute, solo, parent
//                     bus, list of assigned sources.
//   AudioMixer      — manages the bus tree, routes source gains
//                     through the bus chain, and provides mix
//                     presets and snapshot/restore.
//
// This layer sits on top of AudioDevice — it does not replace the
// backend, it manages gain routing and bus organization. Each source's
// effective gain is computed by multiplying its local volume through
// all parent buses' gains (respecting mute/solo).
//
// No engine systems are modified — this is a new audio-side facility.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "audio/Audio.h"

namespace fm {

// ============================================================================
// AudioBus — a named mix bus
// ============================================================================

// A mix bus groups AudioSources and applies a gain stage to them.
// Buses can be nested (a child bus inherits its parent's gain chain).
// Each bus has independent volume, mute, and solo controls.
class AudioBus {
public:
    explicit AudioBus(std::string name) : name_(std::move(name)) {}

    // ---- Identity ----

    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    std::uint32_t id() const { return id_; }

    // ---- Volume / Mute / Solo ----

    // Volume in [0, 1]. Multiplied with parent bus volume.
    void setVolume(float v) { volume_ = fm::clamp(v, 0.0f, 1.0f); }
    float volume() const { return volume_; }

    // Mute: when true, this bus contributes zero gain.
    void setMute(bool m) { muted_ = m; }
    bool muted() const { return muted_; }

    // Solo: when true, only this bus (and its soloed ancestors) are
    // heard; all non-soloed buses are muted. Solo overrides mute.
    void setSolo(bool s) { solo_ = s; }
    bool solo() const { return solo_; }

    // ---- Source assignment ----

    // Adds a source to this bus. The source is tagged with this bus's
    // ID so the mixer can route its gain correctly. Returns false if
    // the source is already assigned to a bus.
    bool addSource(AudioSource* source, std::uint32_t mixerBusId);

    // Removes a source from this bus.
    bool removeSource(AudioSource* source);

    // Returns the number of sources on this bus.
    std::size_t sourceCount() const;

    // Returns all sources on this bus.
    std::vector<AudioSource*> sources() const;

    // ---- Parent bus ----

    // Sets the parent bus (nullptr = top-level / master bus).
    void setParent(AudioBus* parent) { parent_ = parent; }
    AudioBus* parent() const { return parent_; }

    // ---- Gain computation ----

    // Computes the effective gain for this bus, considering its own
    // volume, mute, and solo state, and all parent bus gains.
    // Returns the product of volumes along the chain, or 0 if muted
    // (and not soloed) or if any non-soloed ancestor is muted.
    float computeGain() const;

    // Checks if this bus or any ancestor is soloed.
    bool isSoloedChain() const;

    // Checks if this bus is silenced (muted without solo override,
    // or an ancestor is silenced without solo override).
    bool isSilenced() const;

private:
    std::string name_;
    std::uint32_t id_ = 0;
    float volume_ = 1.0f;
    bool muted_ = false;
    bool solo_ = false;
    AudioBus* parent_ = nullptr;

    // Sources assigned to this bus, mapped to their mixer bus ID.
    std::map<AudioSource*, std::uint32_t> sources_;

    friend class AudioMixer;
};

// ============================================================================
// AudioMixer — manages the bus tree and gain routing
// ============================================================================

// Manages a hierarchy of AudioBuses and routes source gains through
// the bus chain. Provides bus creation, source assignment, gain
// computation, presets, and snapshot/restore.
class AudioMixer {
public:
    static constexpr std::uint32_t InvalidBusId = 0;
    static constexpr const char* DefaultMasterBus = "Master";

    AudioMixer();

    // ---- Bus management ----

    // Creates a new bus with the given name. Returns the bus ID, or
    // InvalidBusId if the name already exists.
    std::uint32_t createBus(const std::string& name);

    // Creates a child bus under the given parent bus ID.
    std::uint32_t createChildBus(std::uint32_t parentId, const std::string& name);

    // Gets a bus by ID, or nullptr if not found.
    AudioBus* getBus(std::uint32_t busId);
    const AudioBus* getBus(std::uint32_t busId) const;

    // Gets a bus by name, or nullptr if not found.
    AudioBus* getBusByName(const std::string& name);

    bool hasBus(std::uint32_t busId) const;

    // Destroys a bus and all its children. Sources assigned to the
    // bus are unassigned (not deleted).
    bool destroyBus(std::uint32_t busId);

    // Destroys all buses (except the master).
    void destroyAll();

    // Returns all bus IDs.
    std::vector<std::uint32_t> busIds() const;

    // Returns all bus names.
    std::vector<std::string> busNames() const;

    std::size_t busCount() const;

    // ---- Source routing ----

    // Assigns a source to a bus. Returns false if the source is
    // already assigned or the bus doesn't exist.
    bool assignSource(AudioSource* source, std::uint32_t busId);

    // Unassigns a source from its current bus.
    bool unassignSource(AudioSource* source);

    // Returns the bus ID a source is assigned to, or InvalidBusId.
    std::uint32_t sourceBusId(const AudioSource* source) const;

    // ---- Gain computation ----

    // Computes the effective gain for a source: source local volume
    // × bus chain gains (respecting mute/solo). Returns the gain in
    // [0, 1] (or 0 if silenced).
    float sourceGain(const AudioSource* source) const;

    // Returns the gain of a bus (including parent chain).
    float busGain(std::uint32_t busId) const;

    // Applies the computed gain to a source's effective output. This
    // sets the source's effective gain (in the null backend, this is
    // stored and queryable; in real backends, the gain is applied to
    // the mixing console). Returns the computed gain.
    float applySourceGain(AudioSource* source) const;

    // Applies gains to all sources on all buses.
    void applyAllGains();

    // ---- Presets ----

    // Saves the current bus state (name, volume, mute, solo, parent)
    // as a preset. Returns the preset ID.
    std::uint32_t savePreset(const std::string& name);

    // Restores a preset: applies all bus volumes, mutes, solos, and
    // parent relationships from the saved preset.
    bool loadPreset(std::uint32_t presetId);

    // Gets a preset name by ID.
    std::string presetName(std::uint32_t presetId) const;

    // Lists all preset names.
    std::vector<std::string> presetNames() const;

    std::size_t presetCount() const;

    // Deletes a preset.
    bool deletePreset(std::uint32_t presetId);

    // ---- Snapshot / Restore ----

    // Saves the full mixer state (all buses, all parameters) as a
    // snapshot. Returns the snapshot ID.
    std::uint32_t saveSnapshot();

    // Restores a snapshot.
    bool restoreSnapshot(std::uint32_t snapshotId);

    std::size_t snapshotCount() const;

    // ---- Master bus ----

    // Returns the master bus ID (created on construction).
    std::uint32_t masterBusId() const { return masterBusId_; }

private:
    // Bus storage: ID → Bus.
    std::map<std::uint32_t, std::unique_ptr<AudioBus>> buses_;
    std::map<AudioSource*, std::uint32_t> sourceToBus_;

    // Preset storage.
    struct Preset {
        std::string name;
        struct BusState {
            std::string name;
            float volume;
            bool muted;
            bool solo;
            std::uint32_t parentId;
        };
        std::vector<BusState> busStates;
    };
    std::map<std::uint32_t, Preset> presets_;

    // Snapshot storage (same structure as preset, but auto-named).
    std::map<std::uint32_t, Preset> snapshots_;

    std::uint32_t nextBusId_ = 1;
    std::uint32_t nextPresetId_ = 1;
    std::uint32_t nextSnapshotId_ = 1;
    std::uint32_t masterBusId_ = 0;

    mutable std::mutex mutex_;

    bool isAnySoloed() const;

    AudioBus* findBusLocked(std::uint32_t busId);
    const AudioBus* findBusLocked(std::uint32_t busId) const;

    void captureState(const Preset& preset);
    void applyState(const Preset& preset);
};

} // namespace fm
