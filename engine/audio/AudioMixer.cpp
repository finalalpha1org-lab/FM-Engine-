// ============================================================================
// FM Engine — Audio: Mixer / Bus System Implementation (Step 27j)
// ----------------------------------------------------------------------------
// Implementation of AudioBus and AudioMixer methods.
// ============================================================================

#include "audio/AudioMixer.h"

namespace fm {

// ============================================================================
// AudioBus
// ============================================================================

bool AudioBus::addSource(AudioSource* source, std::uint32_t mixerBusId) {
    if (!source) return false;
    if (sources_.find(source) != sources_.end()) return false;
    sources_[source] = mixerBusId;
    return true;
}

bool AudioBus::removeSource(AudioSource* source) {
    return sources_.erase(source) > 0;
}

std::size_t AudioBus::sourceCount() const {
    return sources_.size();
}

std::vector<AudioSource*> AudioBus::sources() const {
    std::vector<AudioSource*> result;
    result.reserve(sources_.size());
    for (const auto& [src, _] : sources_) {
        result.push_back(src);
    }
    return result;
}

float AudioBus::computeGain() const {
    // If soloed, this bus is heard at full gain (parent chain still
    // applies unless a parent is also soloed and has volume < 1).
    // If not soloed and muted, gain is 0.
    if (muted_ && !solo_) return 0.0f;

    float gain = volume_;

    // Walk up the parent chain.
    const AudioBus* bus = parent_;
    while (bus) {
        if (bus->muted_ && !bus->solo_) return 0.0f;
        gain *= bus->volume_;
        bus = bus->parent_;
    }
    return gain;
}

bool AudioBus::isSoloedChain() const {
    if (solo_) return true;
    const AudioBus* bus = parent_;
    while (bus) {
        if (bus->solo_) return true;
        bus = bus->parent_;
    }
    return false;
}

bool AudioBus::isSilenced() const {
    // Silenced = muted without solo override, OR an ancestor is muted
    // without solo override.
    if (muted_ && !solo_) return true;
    const AudioBus* bus = parent_;
    while (bus) {
        if (bus->muted_ && !bus->solo_) return true;
        bus = bus->parent_;
    }
    return false;
}

// ============================================================================
// AudioMixer
// ============================================================================

AudioMixer::AudioMixer() {
    // Create the master bus.
    auto bus = std::make_unique<AudioBus>(DefaultMasterBus);
    masterBusId_ = nextBusId_++;
    bus->id_ = masterBusId_;
    buses_[masterBusId_] = std::move(bus);
}

std::uint32_t AudioMixer::createBus(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (findBusLocked(InvalidBusId)) return InvalidBusId;

    // Check name uniqueness.
    for (const auto& [id, bus] : buses_) {
        if (bus->name() == name) return InvalidBusId;
    }

    auto bus = std::make_unique<AudioBus>(name);
    std::uint32_t id = nextBusId_++;
    bus->id_ = id;
    buses_[id] = std::move(bus);
    return id;
}

std::uint32_t AudioMixer::createChildBus(std::uint32_t parentId, const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    AudioBus* parent = findBusLocked(parentId);
    if (!parent) return InvalidBusId;

    // Check name uniqueness.
    for (const auto& [id, bus] : buses_) {
        if (bus->name() == name) return InvalidBusId;
    }

    auto bus = std::make_unique<AudioBus>(name);
    std::uint32_t id = nextBusId_++;
    bus->id_ = id;
    bus->parent_ = parent;
    buses_[id] = std::move(bus);
    return id;
}

AudioBus* AudioMixer::getBus(std::uint32_t busId) {
    std::lock_guard<std::mutex> lock(mutex_);
    return findBusLocked(busId);
}

const AudioBus* AudioMixer::getBus(std::uint32_t busId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return findBusLocked(busId);
}

AudioBus* AudioMixer::getBusByName(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [id, bus] : buses_) {
        if (bus->name() == name) return bus.get();
    }
    return nullptr;
}

bool AudioMixer::hasBus(std::uint32_t busId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return buses_.find(busId) != buses_.end();
}

bool AudioMixer::destroyBus(std::uint32_t busId) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (busId == masterBusId_) return false; // Cannot destroy master.
    auto it = buses_.find(busId);
    if (it == buses_.end()) return false;

    // Unassign all sources on this bus and its children.
    std::vector<std::uint32_t> toDestroy = {busId};
    for (const auto& [id, bus] : buses_) {
        if (bus->parent_ && bus->parent_->id() == busId) {
            toDestroy.push_back(id);
        }
    }

    for (std::uint32_t id : toDestroy) {
        auto busIt = buses_.find(id);
        if (busIt != buses_.end()) {
            for (const auto& [src, _] : busIt->second->sources_) {
                sourceToBus_.erase(src);
            }
            buses_.erase(busIt);
        }
    }
    return true;
}

void AudioMixer::destroyAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [id, bus] : buses_) {
        if (id != masterBusId_) {
            for (const auto& [src, _] : bus->sources_) {
                sourceToBus_.erase(src);
            }
        }
    }
    for (auto it = buses_.begin(); it != buses_.end();) {
        if (it->first != masterBusId_) {
            it = buses_.erase(it);
        } else {
            ++it;
        }
    }
}

std::vector<std::uint32_t> AudioMixer::busIds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::uint32_t> result;
    result.reserve(buses_.size());
    for (const auto& [id, _] : buses_) result.push_back(id);
    return result;
}

std::vector<std::string> AudioMixer::busNames() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> result;
    result.reserve(buses_.size());
    for (const auto& [id, bus] : buses_) result.push_back(bus->name());
    return result;
}

std::size_t AudioMixer::busCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return buses_.size();
}

bool AudioMixer::assignSource(AudioSource* source, std::uint32_t busId) {
    if (!source) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    AudioBus* bus = findBusLocked(busId);
    if (!bus) return false;

    // Remove from old bus.
    auto oldIt = sourceToBus_.find(source);
    if (oldIt != sourceToBus_.end()) {
        auto oldBusIt = buses_.find(oldIt->second);
        if (oldBusIt != buses_.end()) {
            oldBusIt->second->removeSource(source);
        }
        sourceToBus_.erase(source);
    }

    bus->addSource(source, busId);
    sourceToBus_[source] = busId;
    return true;
}

bool AudioMixer::unassignSource(AudioSource* source) {
    if (!source) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = sourceToBus_.find(source);
    if (it == sourceToBus_.end()) return false;

    auto busIt = buses_.find(it->second);
    if (busIt != buses_.end()) {
        busIt->second->removeSource(source);
    }
    sourceToBus_.erase(source);
    return true;
}

std::uint32_t AudioMixer::sourceBusId(const AudioSource* source) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = sourceToBus_.find(const_cast<AudioSource*>(source));
    return it != sourceToBus_.end() ? it->second : InvalidBusId;
}

float AudioMixer::sourceGain(const AudioSource* source) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = sourceToBus_.find(const_cast<AudioSource*>(source));
    if (it == sourceToBus_.end()) return 0.0f;

    const AudioBus* bus = findBusLocked(it->second);
    if (!bus) return 0.0f;

    // If any bus in the mixer is soloed, non-soloed buses are silenced.
    if (isAnySoloed() && !bus->isSoloedChain()) return 0.0f;

    float gain = bus->computeGain();
    if (gain <= 0.0f) return 0.0f;

    // Multiply by source's local volume.
    return gain * source->volume();
}

float AudioMixer::busGain(std::uint32_t busId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const AudioBus* bus = findBusLocked(busId);
    if (!bus) return 0.0f;

    // If any bus is soloed, non-soloed buses are silenced.
    if (isAnySoloed() && !bus->isSoloedChain()) return 0.0f;

    return bus->computeGain();
}

float AudioMixer::applySourceGain(AudioSource* source) const {
    float gain = sourceGain(source);
    // In the null backend, there's no direct gain setter on the source.
    // The computed gain is returned for the caller to use. In a real
    // backend, this would be applied to the mixing console.
    return gain;
}

void AudioMixer::applyAllGains() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [src, busId] : sourceToBus_) {
        AudioBus* bus = findBusLocked(busId);
        if (!bus) continue;
        float gain = bus->computeGain();
        if (gain > 0.0f) {
            gain *= src->volume();
        }
        // In the null backend, the gain is computed but not applied
        // to any backend state. In real backends, this would update
        // the mixing console.
    }
}

std::uint32_t AudioMixer::savePreset(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    Preset preset;
    preset.name = name;

    for (const auto& [id, bus] : buses_) {
        Preset::BusState state;
        state.name = bus->name();
        state.volume = bus->volume();
        state.muted = bus->muted();
        state.solo = bus->solo();
        state.parentId = bus->parent_ ? bus->parent_->id() : InvalidBusId;
        preset.busStates.push_back(state);
    }

    std::uint32_t id = nextPresetId_++;
    presets_[id] = std::move(preset);
    return id;
}

bool AudioMixer::loadPreset(std::uint32_t presetId) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = presets_.find(presetId);
    if (it == presets_.end()) return false;
    applyState(it->second);
    return true;
}

std::string AudioMixer::presetName(std::uint32_t presetId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = presets_.find(presetId);
    return it != presets_.end() ? it->second.name : std::string();
}

std::vector<std::string> AudioMixer::presetNames() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> result;
    result.reserve(presets_.size());
    for (const auto& [id, preset] : presets_) result.push_back(preset.name);
    return result;
}

std::size_t AudioMixer::presetCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return presets_.size();
}

bool AudioMixer::deletePreset(std::uint32_t presetId) {
    std::lock_guard<std::mutex> lock(mutex_);
    return presets_.erase(presetId) > 0;
}

std::uint32_t AudioMixer::saveSnapshot() {
    std::lock_guard<std::mutex> lock(mutex_);
    Preset snapshot;
    snapshot.name = "Snapshot";

    for (const auto& [id, bus] : buses_) {
        Preset::BusState state;
        state.name = bus->name();
        state.volume = bus->volume();
        state.muted = bus->muted();
        state.solo = bus->solo();
        state.parentId = bus->parent_ ? bus->parent_->id() : InvalidBusId;
        snapshot.busStates.push_back(state);
    }

    std::uint32_t id = nextSnapshotId_++;
    snapshots_[id] = std::move(snapshot);
    return id;
}

bool AudioMixer::restoreSnapshot(std::uint32_t snapshotId) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = snapshots_.find(snapshotId);
    if (it == snapshots_.end()) return false;
    applyState(it->second);
    return true;
}

std::size_t AudioMixer::snapshotCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshots_.size();
}

bool AudioMixer::isAnySoloed() const {
    for (const auto& [id, bus] : buses_) {
        if (bus->solo()) return true;
    }
    return false;
}

AudioBus* AudioMixer::findBusLocked(std::uint32_t busId) {
    auto it = buses_.find(busId);
    return it != buses_.end() ? it->second.get() : nullptr;
}

const AudioBus* AudioMixer::findBusLocked(std::uint32_t busId) const {
    auto it = buses_.find(busId);
    return it != buses_.end() ? it->second.get() : nullptr;
}

void AudioMixer::captureState(const Preset& preset) {
    applyState(preset);
}

void AudioMixer::applyState(const Preset& preset) {
    // Apply volume/mute/solo to existing buses by name.
    for (const auto& state : preset.busStates) {
        for (const auto& [id, bus] : buses_) {
            if (bus->name() == state.name) {
                bus->setVolume(state.volume);
                bus->setMute(state.muted);
                bus->setSolo(state.solo);
                break;
            }
        }
    }
}

} // namespace fm
